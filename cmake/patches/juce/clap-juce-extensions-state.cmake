set(wrapper "${CMAKE_CURRENT_SOURCE_DIR}/src/wrapper/clap-juce-wrapper.cpp")
file(READ "${wrapper}" text)
if(text MATCHES "hba/host/session_processor.h")
    return()
endif()
set(include "#include <juce_audio_processors/juce_audio_processors.h>")
string(REPLACE "${include}" "${include}\n#include <hba/host/session_processor.h>\n#include <limits>" text "${text}")
string(FIND "${text}" "    juce::MemoryBlock chunkMemory;" start)
string(FIND "${text}" "    bool guiCocoaAttach(" end)
if(start LESS 0 OR end LESS start)
    message(FATAL_ERROR "Cannot locate the pinned CLAP state methods")
endif()
string(SUBSTRING "${text}" 0 ${start} prefix)
string(SUBSTRING "${text}" ${end} -1 suffix)
set(methods [=[
  public:
    bool implementsState() const noexcept override { return true; }

    bool stateSave(const clap_ostream *stream) noexcept override
    {
        if (!processor || !stream || !stream->write)
            return false;
        try
        {
            juce::ScopedLock lock(stateInformationLock);
            juce::MemoryBlock bytes;
            processor->getStateInformation(bytes);
            auto remaining = bytes.getSize();
            if (!remaining || remaining > (std::numeric_limits<int>::max)())
                return false;
            auto data = static_cast<const uint8_t *>(bytes.getData());
            while (remaining)
            {
                const auto n = stream->write(stream, data, remaining);
                if (n <= 0 || static_cast<uint64_t>(n) > remaining)
                    return false;
                remaining -= static_cast<size_t>(n);
                data += n;
            }
            return true;
        }
        catch (...) { return false; }
    }

    bool stateLoad(const clap_istream *stream) noexcept override
    {
        auto *session = dynamic_cast<hba::host::SessionProcessor *>(processor.get());
        if (!session || !stream || !stream->read)
            return false;
        try
        {
            juce::ScopedLock lock(stateInformationLock);
            juce::MemoryBlock bytes;
            char block[4096];
            for (;;)
            {
                const auto n = stream->read(stream, block, sizeof(block));
                if (n == 0)
                    break;
                if (n < 0 || static_cast<uint64_t>(n) > sizeof(block) ||
                    static_cast<size_t>(n) > (std::numeric_limits<int>::max)() - bytes.getSize())
                    return false;
                bytes.append(block, static_cast<size_t>(n));
            }
            if (bytes.isEmpty() || !session->restoreSession(bytes.getData(), static_cast<int>(bytes.getSize())))
                return false;
        }
        catch (...) { return false; }
        if (_host.canUseParams())
            _host.paramsRescan(CLAP_PARAM_RESCAN_VALUES);
        return true;
    }

  public:
#if JUCE_MAC
]=])
string(REGEX REPLACE "\n$" "" text "${prefix}${methods}${suffix}")
file(CONFIGURE OUTPUT "${wrapper}" CONTENT "@text@" @ONLY NEWLINE_STYLE LF)
