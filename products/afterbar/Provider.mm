// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
#if !__has_feature(objc_arc)
#error "Compile Afterbar Provider.mm with -fobjc-arc so response data survives the NSURLSession callback."
#endif
#include "Provider.h"
#import <Foundation/Foundation.h>
#import <Security/Security.h>
#include <stdexcept>

@interface HBAAfterbarEndpoint : NSObject <NSURLSessionTaskDelegate>
@end

@implementation HBAAfterbarEndpoint
- (void)URLSession:(NSURLSession*)session
                          task:(NSURLSessionTask*)task
    willPerformHTTPRedirection:(NSHTTPURLResponse*)response
                    newRequest:(NSURLRequest*)request
             completionHandler:(void (^)(NSURLRequest*))completion {
    completion(nil);
}
@end

namespace afterbar {
std::string post(const std::string& key, const std::string& body, std::stop_token stop) {
    checkRequest(key, stop);
    @autoreleasepool {
        auto* config = [NSURLSessionConfiguration ephemeralSessionConfiguration];
        config.HTTPShouldSetCookies = NO;
        config.URLCache = nil;
        auto* session = [NSURLSession sessionWithConfiguration:config
                                                      delegate:[HBAAfterbarEndpoint new]
                                                 delegateQueue:nil];
        auto* url = [NSURL URLWithString:@"https://api.openai.com/v1/responses"];
        auto* request = [NSMutableURLRequest requestWithURL:url];
        request.HTTPMethod = @"POST";
        [request setValue:@"application/json" forHTTPHeaderField:@"Content-Type"];
        [request setValue:[@"Bearer " stringByAppendingString:[NSString stringWithUTF8String:key.c_str()]]
            forHTTPHeaderField:@"Authorization"];
        request.HTTPBody = [NSData dataWithBytes:body.data() length:body.size()];
        auto done = dispatch_semaphore_create(0);
        __block NSData* result = nil;
        __block NSInteger status = 0;
        __block NSInteger failure = 0;
        __block NSString* mime = nil;
        auto* task = [session dataTaskWithRequest:request
                                completionHandler:^(NSData* data, NSURLResponse* response, NSError* error) {
                                  status = [(NSHTTPURLResponse*)response statusCode];
                                  failure = error.code;
                                  mime = response.MIMEType;
                                  result = data;
                                  dispatch_semaphore_signal(done);
                                }];
        std::stop_callback cancel(stop, [task] { [task cancel]; });
        [task resume];
        dispatch_semaphore_wait(done, DISPATCH_TIME_FOREVER);
        [session finishTasksAndInvalidate];
        if (stop.stop_requested())
            throw std::runtime_error("Cancelled.");
        if (failure)
            throw std::runtime_error("Network error " + std::to_string(failure) + ". Check your connection.");
        return responseBody(status, mime ? mime.UTF8String : "",
                            {static_cast<const char*>(result.bytes), result.length});
    }
}
} // namespace afterbar

std::string afterbar::credential(Credential action, const std::string& value) {
    return keychainItem("com.humanbeingaudio.research.afterbar.openai", action, value);
}

std::string afterbar::keychainItem(const std::string& service, Credential action, const std::string& value) {
    @autoreleasepool {
        NSDictionary* identity = @{
            (__bridge id)kSecClass : (__bridge id)kSecClassGenericPassword,
            (__bridge id)kSecAttrService : [NSString stringWithUTF8String:service.c_str()],
            (__bridge id)kSecAttrAccount : @"OpenAI API key"
        };
        NSMutableDictionary* query = [identity mutableCopy];
        OSStatus status;
        if (action == Credential::exists) {
            // Attributes are stored unencrypted. Only the item's data is behind the access control list.
            query[(__bridge id)kSecReturnAttributes] = @YES;
            query[(__bridge id)kSecMatchLimit] = (__bridge id)kSecMatchLimitOne;
            CFTypeRef item = nullptr;
            status = SecItemCopyMatching((__bridge CFDictionaryRef)query, &item);
            NSDictionary* attributes = CFBridgingRelease(item);
            if (status == errSecSuccess && attributes)
                return "saved";
        } else if (action == Credential::load) {
            query[(__bridge id)kSecReturnData] = @YES;
            query[(__bridge id)kSecMatchLimit] = (__bridge id)kSecMatchLimitOne;
            CFTypeRef item = nullptr;
            status = SecItemCopyMatching((__bridge CFDictionaryRef)query, &item);
            NSData* bytes = CFBridgingRelease(item);
            if (status == errSecSuccess && bytes.length)
                return std::string((const char*)bytes.bytes, bytes.length);
        } else if (action == Credential::save) {
            NSData* bytes = [NSData dataWithBytes:value.data() length:value.size()];
            query[(__bridge id)kSecValueData] = bytes;
            query[(__bridge id)kSecAttrLabel] = @"Afterbar OpenAI API key";
            status = SecItemAdd((__bridge CFDictionaryRef)query, nullptr);
            if (status == errSecDuplicateItem)
                status = SecItemUpdate((__bridge CFDictionaryRef)identity,
                                       (__bridge CFDictionaryRef) @{(__bridge id)kSecValueData : bytes});
            if (status == errSecSuccess)
                return value;
        } else {
            status = SecItemDelete((__bridge CFDictionaryRef)identity);
            if (status == errSecSuccess)
                return {};
        }
        if (status == errSecItemNotFound) {
            if (action == Credential::exists || action == Credential::forget)
                return {};
            throw std::runtime_error("No key saved. Connect to OpenAI.");
        }
        throw std::runtime_error("Could not reach " + std::string(vaultName) + " (" + std::to_string(status) +
                                 "). Allow access when asked, or untick Keep in " + vaultName + ".");
    }
}
