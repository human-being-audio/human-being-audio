// SPDX-License-Identifier: AGPL-3.0-or-later
// A host for the simulator: finds the probe's Audio Unit by the product's codes, loads it out of process as an iOS
// host does, renders noise through it offline and prints what came back. Exit code 0 only if the Audio Unit rendered
// finite, non-silent audio. Built and run by README.md's commands; it links no JUCE.
#import <AVFAudio/AVFAudio.h>
#import <AudioToolbox/AudioToolbox.h>
#import <CoreAudioKit/CoreAudioKit.h>
#import <Foundation/Foundation.h>

#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>

namespace {
constexpr double kSampleRate = 48000.0;
constexpr AUAudioFrameCount kBlock = 256;
constexpr int kBlocks = 188; // one second

OSType fourCharCode(const char* text) {
    return (OSType(text[0]) << 24) | (OSType(text[1]) << 16) | (OSType(text[2]) << 8) | OSType(text[3]);
}

// Runs the main run loop until `done` or the timeout: the Audio Unit's completion handlers arrive on it.
bool waitFor(const bool& done, double seconds) {
    const CFAbsoluteTime end = CFAbsoluteTimeGetCurrent() + seconds;
    while (!done && CFAbsoluteTimeGetCurrent() < end)
        CFRunLoopRunInMode(kCFRunLoopDefaultMode, 0.05, true);
    return done;
}
} // namespace

int main(int argc, char** argv) {
    @autoreleasepool {
        if (argc < 4 || std::strlen(argv[1]) != 4 || std::strlen(argv[2]) != 4 || std::strlen(argv[3]) != 4) {
            std::fprintf(stderr, "usage: render_probe <type> <subtype> <manufacturer> [seconds to stay loaded], "
                                 "e.g. aumf Dpty Hbmu\n");
            return 2;
        }
        AudioComponentDescription wanted{};
        wanted.componentType = fourCharCode(argv[1]);
        wanted.componentSubType = fourCharCode(argv[2]);
        wanted.componentManufacturer = fourCharCode(argv[3]);

        NSArray<AVAudioUnitComponent*>* found =
            [[AVAudioUnitComponentManager sharedAudioUnitComponentManager] componentsMatchingDescription:wanted];
        std::printf("registered: %lu\n", static_cast<unsigned long>(found.count));
        if (found.count == 0)
            return 1;
        AVAudioUnitComponent* component = found.firstObject;
        std::printf("name: %s | manufacturer: %s | version: %s | sandbox safe: %d\n", component.name.UTF8String,
                    component.manufacturerName.UTF8String, component.versionString.UTF8String, component.isSandboxSafe);

        __block AUAudioUnit* unit = nil;
        __block NSError* failure = nil;
        __block bool loaded = false;
        const CFAbsoluteTime started = CFAbsoluteTimeGetCurrent();
        [AUAudioUnit instantiateWithComponentDescription:component.audioComponentDescription
                                                 options:kAudioComponentInstantiation_LoadOutOfProcess
                                       completionHandler:^(AUAudioUnit* made, NSError* error) {
                                         unit = made;
                                         failure = error;
                                         loaded = true;
                                       }];
        if (!waitFor(loaded, 30.0) || unit == nil) {
            std::printf("instantiate: failed (%s)\n",
                        failure ? failure.localizedDescription.UTF8String : "no answer in 30 s");
            return 1;
        }
        std::printf("instantiate: out of process in %.0f ms | parameters: %lu | factory presets: %lu | latency: %.4f s"
                    " | tail: %.3f s\n",
                    (CFAbsoluteTimeGetCurrent() - started) * 1000.0,
                    static_cast<unsigned long>(unit.parameterTree.allParameters.count),
                    static_cast<unsigned long>(unit.factoryPresets.count), unit.latency, unit.tailTime);

        AVAudioFormat* format = [[AVAudioFormat alloc] initStandardFormatWithSampleRate:kSampleRate channels:2];
        NSError* error = nil;
        if (![unit.inputBusses[0] setFormat:format error:&error] || ![unit.outputBusses[0] setFormat:format
                                                                                               error:&error]) {
            std::printf("format: refused (%s)\n", error.localizedDescription.UTF8String);
            return 1;
        }
        unit.maximumFramesToRender = kBlock;
        if (![unit allocateRenderResourcesAndReturnError:&error]) {
            std::printf("allocateRenderResources: failed (%s)\n", error.localizedDescription.UTF8String);
            return 1;
        }

        AVAudioPCMBuffer* input = [[AVAudioPCMBuffer alloc] initWithPCMFormat:format frameCapacity:kBlock];
        AVAudioPCMBuffer* output = [[AVAudioPCMBuffer alloc] initWithPCMFormat:format frameCapacity:kBlock];
        input.frameLength = output.frameLength = kBlock;
        AudioBufferList* inputList = input.mutableAudioBufferList;
        AURenderPullInputBlock pull = ^AUAudioUnitStatus(AudioUnitRenderActionFlags*, const AudioTimeStamp*,
                                                         AUAudioFrameCount frames, NSInteger, AudioBufferList* data) {
          for (UInt32 channel = 0; channel < data->mNumberBuffers; ++channel) {
              auto* to = static_cast<float*>(data->mBuffers[channel].mData);
              const auto* from = static_cast<const float*>(inputList->mBuffers[channel].mData);
              for (AUAudioFrameCount i = 0; i < frames; ++i)
                  to[i] = from[i];
          }
          return noErr;
        };

        AURenderBlock render = unit.renderBlock;
        unsigned seed = 2027;
        double sum = 0.0, peak = 0.0;
        long nonFinite = 0;
        AudioTimeStamp time{};
        time.mFlags = kAudioTimeStampSampleTimeValid;
        for (int block = 0; block < kBlocks; ++block) {
            for (UInt32 channel = 0; channel < 2; ++channel) {
                auto* samples = static_cast<float*>(inputList->mBuffers[channel].mData);
                for (AUAudioFrameCount i = 0; i < kBlock; ++i) {
                    seed = seed * 1664525u + 1013904223u;
                    samples[i] = (static_cast<float>(seed >> 8) / 8388608.0f - 1.0f) * 0.25f;
                }
            }
            AudioUnitRenderActionFlags flags = 0;
            AudioBufferList* outputList = output.mutableAudioBufferList;
            const AUAudioUnitStatus status = render(&flags, &time, kBlock, 0, outputList, pull);
            if (status != noErr) {
                std::printf("render: block %d failed with status %d\n", block, static_cast<int>(status));
                return 1;
            }
            for (UInt32 channel = 0; channel < 2; ++channel) {
                const auto* samples = static_cast<const float*>(outputList->mBuffers[channel].mData);
                for (AUAudioFrameCount i = 0; i < kBlock; ++i) {
                    if (!std::isfinite(samples[i])) {
                        ++nonFinite;
                        continue;
                    }
                    sum += static_cast<double>(samples[i]) * samples[i];
                    peak = std::fmax(peak, std::fabs(samples[i]));
                }
            }
            time.mSampleTime += kBlock;
        }
        const double rms = std::sqrt(sum / (2.0 * kBlock * kBlocks));
        std::printf("render: %d blocks of %u at %.0f Hz | rms %.5f | peak %.5f | non-finite %ld\n", kBlocks, kBlock,
                    kSampleRate, rms, peak, nonFinite);

        __block bool viewAnswered = false;
        __block bool hasView = false;
        [unit requestViewControllerWithCompletionHandler:^(AUViewControllerBase* controller) {
          hasView = controller != nil;
          viewAnswered = true;
        }];
        waitFor(viewAnswered, 10.0);
        std::printf("view controller: %s\n", !viewAnswered ? "no answer in 10 s" : hasView ? "provided" : "none");

        // Long enough to read the extension process's footprint from the Mac (README.md).
        if (argc > 4) {
            std::fflush(stdout);
            const bool never = false;
            waitFor(never, std::atof(argv[4]));
        }

        [unit deallocateRenderResources];
        return nonFinite == 0 && rms > 1e-5 ? 0 : 1;
    }
}
