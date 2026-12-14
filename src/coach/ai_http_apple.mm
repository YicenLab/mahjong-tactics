#include "coach/ai_http_internal.hpp"

#import <Foundation/Foundation.h>

#include <dispatch/dispatch.h>

#include <algorithm>
#include <mutex>
#include <string>

@interface MTCoachStreamDelegate : NSObject <NSURLSessionDataDelegate>
- (instancetype)initWithSemaphore:(dispatch_semaphore_t)sem
                       cancelFlag:(const std::atomic<bool>*)cancelFlag
                          onChunk:(std::function<void(const char*, size_t)>)onChunk;
- (mt::coach_http::StreamResult)snapshotResult;
@end

@implementation MTCoachStreamDelegate {
    dispatch_semaphore_t _doneSem;
    const std::atomic<bool>* _cancelFlag;
    std::function<void(const char*, size_t)> _onChunk;
    std::mutex _mtx;
    int _statusCode;
    bool _transportOk;
    std::string _transportError;
    std::string _rawErrorBody;
}

- (instancetype)initWithSemaphore:(dispatch_semaphore_t)sem
                       cancelFlag:(const std::atomic<bool>*)cancelFlag
                          onChunk:(std::function<void(const char*, size_t)>)onChunk {
    self = [super init];
    if (self) {
        _doneSem = sem;
        _cancelFlag = cancelFlag;
        _onChunk = std::move(onChunk);
        _statusCode = 0;
        _transportOk = false;
    }
    return self;
}

- (void)URLSession:(NSURLSession*)session
          dataTask:(NSURLSessionDataTask*)dataTask
didReceiveResponse:(NSURLResponse*)response
 completionHandler:(void (^)(NSURLSessionResponseDisposition))completionHandler {
    (void)session;
    (void)dataTask;
    if ([response isKindOfClass:[NSHTTPURLResponse class]]) {
        std::lock_guard<std::mutex> lk(_mtx);
        _statusCode = static_cast<int>(((NSHTTPURLResponse*)response).statusCode);
    }
    if (_cancelFlag && _cancelFlag->load()) {
        completionHandler(NSURLSessionResponseCancel);
    } else {
        completionHandler(NSURLSessionResponseAllow);
    }
}

- (void)URLSession:(NSURLSession*)session
          dataTask:(NSURLSessionDataTask*)dataTask
    didReceiveData:(NSData*)data {
    (void)session;
    if (_cancelFlag && _cancelFlag->load()) {
        [dataTask cancel];
        return;
    }
    if (!data || data.length == 0) return;

    int code = 0;
    {
        std::lock_guard<std::mutex> lk(_mtx);
        code = _statusCode;
        if (code >= 400) {
            if (_rawErrorBody.size() < 4096) {
                const size_t take = std::min<size_t>(4096 - _rawErrorBody.size(), static_cast<size_t>(data.length));
                _rawErrorBody.append(static_cast<const char*>(data.bytes), take);
            }
            return;
        }
    }
    if (_onChunk) {
        _onChunk(static_cast<const char*>(data.bytes), static_cast<size_t>(data.length));
    }
}

- (void)URLSession:(NSURLSession*)session
              task:(NSURLSessionTask*)task
didCompleteWithError:(NSError*)error {
    (void)session;
    (void)task;
    {
        std::lock_guard<std::mutex> lk(_mtx);
        if (!error) {
            _transportOk = true;
        } else if ([error.domain isEqualToString:NSURLErrorDomain] && error.code == NSURLErrorCancelled) {
            _transportOk = (_cancelFlag && _cancelFlag->load());
            if (!_transportOk) {
                _transportError = "请求发送或接收响应失败，请检查网络与接口地址。";
            }
        } else {
            _transportOk = false;
            _transportError = "请求发送或接收响应失败，请检查网络与接口地址。";
        }
    }
    dispatch_semaphore_signal(_doneSem);
}

- (mt::coach_http::StreamResult)snapshotResult {
    std::lock_guard<std::mutex> lk(_mtx);
    mt::coach_http::StreamResult res;
    res.status_code = _statusCode;
    res.transport_ok = _transportOk;
    res.transport_error = _transportError;
    res.raw_error_body = _rawErrorBody;
    return res;
}

@end

namespace mt::coach_http {
namespace {

NSURL* build_endpoint_url(const std::string& base_url, const std::string& suffix) {
    std::string full = base_url;
    while (!full.empty() && full.back() == '/') full.pop_back();
    if (full.empty()) return nil;
    full += suffix;
    NSString* str = [NSString stringWithUTF8String:full.c_str()];
    if (!str) return nil;
    NSURLComponents* comp = [NSURLComponents componentsWithString:str];
    if (!comp || !comp.scheme || !comp.host || comp.host.length == 0) return nil;
    NSString* scheme = comp.scheme.lowercaseString;
    if (![scheme isEqualToString:@"http"] && ![scheme isEqualToString:@"https"]) return nil;
    return comp.URL;
}

} // namespace

StreamResult post_sse_stream(
    const std::string& base_url,
    const std::string& api_key,
    const std::string& payload_json,
    const std::atomic<bool>& cancel_flag,
    const std::function<void(const char*, size_t)>& on_chunk) {
    StreamResult res;
    @autoreleasepool {
        NSURL* url = build_endpoint_url(base_url, "/chat/completions");
        if (!url) {
            res.transport_error = "AI 接口 URL 格式无效：" + base_url;
            return res;
        }

        NSMutableURLRequest* req = [NSMutableURLRequest requestWithURL:url
                                                           cachePolicy:NSURLRequestReloadIgnoringLocalCacheData
                                                       timeoutInterval:60.0];
        req.HTTPMethod = @"POST";
        [req setValue:@"application/json" forHTTPHeaderField:@"Content-Type"];
        [req setValue:@"text/event-stream" forHTTPHeaderField:@"Accept"];
        [req setValue:@"MahjongTactics/0.1" forHTTPHeaderField:@"User-Agent"];
        if (!api_key.empty()) {
            NSString* auth = [NSString stringWithFormat:@"Bearer %s", api_key.c_str()];
            [req setValue:auth forHTTPHeaderField:@"Authorization"];
        }
        req.HTTPBody = [NSData dataWithBytes:payload_json.data() length:payload_json.size()];

        dispatch_semaphore_t sem = dispatch_semaphore_create(0);
        MTCoachStreamDelegate* delegate = [[MTCoachStreamDelegate alloc] initWithSemaphore:sem
                                                                                cancelFlag:&cancel_flag
                                                                                   onChunk:on_chunk];
        NSURLSessionConfiguration* cfg = [NSURLSessionConfiguration ephemeralSessionConfiguration];
        cfg.timeoutIntervalForRequest = 30.0;
        cfg.timeoutIntervalForResource = 120.0;
        NSURLSession* session = [NSURLSession sessionWithConfiguration:cfg
                                                              delegate:delegate
                                                         delegateQueue:nil];
        NSURLSessionDataTask* task = [session dataTaskWithRequest:req];
        [task resume];

        while (true) {
            dispatch_time_t deadline = dispatch_time(DISPATCH_TIME_NOW, static_cast<int64_t>(100) * NSEC_PER_MSEC);
            if (dispatch_semaphore_wait(sem, deadline) == 0) break;
            if (cancel_flag.load()) {
                [task cancel];
            }
        }

        [session finishTasksAndInvalidate];
        res = [delegate snapshotResult];
    }
    return res;
}

std::pair<bool, std::string> test_models_endpoint(
    const std::string& base_url,
    const std::string& api_key) {
    if (base_url.empty()) return {false, "请先填写 Base URL"};
    @autoreleasepool {
        NSURL* url = build_endpoint_url(base_url, "/models");
        if (!url) return {false, "Base URL 格式无效"};

        NSMutableURLRequest* req = [NSMutableURLRequest requestWithURL:url
                                                           cachePolicy:NSURLRequestReloadIgnoringLocalCacheData
                                                       timeoutInterval:8.0];
        req.HTTPMethod = @"GET";
        [req setValue:@"application/json" forHTTPHeaderField:@"Accept"];
        [req setValue:@"MahjongTactics/0.1" forHTTPHeaderField:@"User-Agent"];
        if (!api_key.empty()) {
            NSString* auth = [NSString stringWithFormat:@"Bearer %s", api_key.c_str()];
            [req setValue:auth forHTTPHeaderField:@"Authorization"];
        }

        NSURLSessionConfiguration* cfg = [NSURLSessionConfiguration ephemeralSessionConfiguration];
        cfg.timeoutIntervalForRequest = 8.0;
        cfg.timeoutIntervalForResource = 12.0;
        NSURLSession* session = [NSURLSession sessionWithConfiguration:cfg];

        __block BOOL request_ok = NO;
        __block NSInteger status_code = 0;
        dispatch_semaphore_t sem = dispatch_semaphore_create(0);
        NSURLSessionDataTask* task = [session dataTaskWithRequest:req
                                                completionHandler:^(NSData* data, NSURLResponse* response, NSError* error) {
            (void)data;
            if (!error && [response isKindOfClass:[NSHTTPURLResponse class]]) {
                request_ok = YES;
                status_code = ((NSHTTPURLResponse*)response).statusCode;
            }
            dispatch_semaphore_signal(sem);
        }];
        [task resume];
        dispatch_time_t timeout = dispatch_time(DISPATCH_TIME_NOW, static_cast<int64_t>(12) * NSEC_PER_SEC);
        if (dispatch_semaphore_wait(sem, timeout) != 0) {
            [task cancel];
            request_ok = NO;
        }
        [session finishTasksAndInvalidate];

        if (!request_ok) return {false, "连接超时或网络不可达"};
        if (status_code >= 200 && status_code < 300) {
            return {true, "连通正常（HTTP " + std::to_string(status_code) + "）"};
        }
        if (status_code == 401 || status_code == 403) {
            return {false, "鉴权失败（HTTP " + std::to_string(status_code) + "），请检查 API Key"};
        }
        return {true, "已到达接口（HTTP " + std::to_string(status_code) + "，部分兼容服务未开放 /models）"};
    }
}

} // namespace mt::coach_http
