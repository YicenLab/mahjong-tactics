#include "app/app_controller.hpp"
#include "ui/app_frame.hpp"
#include "ui/theme.hpp"

#import <CoreGraphics/CoreGraphics.h>
#import <Foundation/Foundation.h>
#import <Metal/Metal.h>
#import <MetalKit/MetalKit.h>
#import <QuartzCore/QuartzCore.h>
#import <UIKit/UIKit.h>

#include <imgui.h>
#include <imgui_impl_metal.h>

#include <algorithm>
#include <cfloat>
#include <chrono>
#include <cmath>
#include <exception>
#include <filesystem>
#include <memory>
#include <string>
#include <system_error>

namespace mt::ui {

bool ios_open_url_in_browser(const std::string& url) {
    NSString* nsStr = [NSString stringWithUTF8String:url.c_str()];
    if (!nsStr) return false;
    NSURL* nsUrl = [NSURL URLWithString:nsStr];
    if (!nsUrl) return false;
    dispatch_async(dispatch_get_main_queue(), ^{
        UIApplication* app = [UIApplication sharedApplication];
        if ([app canOpenURL:nsUrl]) {
            [app openURL:nsUrl options:@{} completionHandler:nil];
        }
    });
    return true;
}

} // namespace mt::ui

namespace {

std::filesystem::path nsstring_to_path(NSString* str) {
    if (!str || str.length == 0) return {};
    const char* utf8 = [str UTF8String];
    if (!utf8) return {};
    return mt::AppConfig::utf8_to_path(utf8);
}

std::filesystem::path resolve_ios_userdata_root(const std::filesystem::path& asset_fallback = {}) {
    NSArray<NSString*>* docs = NSSearchPathForDirectoriesInDomains(NSDocumentDirectory, NSUserDomainMask, YES);
    const std::filesystem::path docs_root = docs.count > 0 ? nsstring_to_path(docs.firstObject) : std::filesystem::path{};
    if (!docs_root.empty()) return docs_root / "userdata";
    return asset_fallback.empty() ? std::filesystem::path{} : (asset_fallback / "userdata");
}

void uncaught_objc_exception_handler(NSException* exception) {
    const char* name = exception.name ? [exception.name UTF8String] : "UnknownException";
    const char* reason = exception.reason ? [exception.reason UTF8String] : "(no reason)";
    std::string msg = std::string("[ObjC] Uncaught exception ") + (name ? name : "") + ": " + (reason ? reason : "");
    for (NSString* sym in exception.callStackSymbols) {
        const char* s = [sym UTF8String];
        if (s) {
            msg += "\n  ";
            msg += s;
        }
    }
    mt::ui::append_crash_log(resolve_ios_userdata_root(), msg);
}

} // namespace

@interface MTMetalView : MTKView <UIKeyInput>
@property (nonatomic, copy) void (^onActivity)(void);
@property (nonatomic, assign) BOOL textInputWanted;
@end

@implementation MTMetalView {
    UITouch* _activeTouch;
}

- (instancetype)initWithFrame:(CGRect)frame device:(id<MTLDevice>)device {
    self = [super initWithFrame:frame device:device];
    if (self) {
        self.multipleTouchEnabled = NO;
        self.userInteractionEnabled = YES;
    }
    return self;
}

- (UITextAutocorrectionType)autocorrectionType {
    return UITextAutocorrectionTypeNo;
}

- (UITextAutocapitalizationType)autocapitalizationType {
    return UITextAutocapitalizationTypeNone;
}

- (UITextSpellCheckingType)spellCheckingType {
    return UITextSpellCheckingTypeNo;
}

- (UIReturnKeyType)returnKeyType {
    return UIReturnKeyDone;
}

- (BOOL)canBecomeFirstResponder {
    return YES;
}

- (BOOL)hasText {
    return YES;
}

- (void)insertText:(NSString*)text {
    if (!ImGui::GetCurrentContext() || !text) return;
    ImGuiIO& io = ImGui::GetIO();
    if ([text isEqualToString:@"\n"] || [text isEqualToString:@"\r"]) {
        io.AddKeyEvent(ImGuiKey_Enter, true);
        io.AddKeyEvent(ImGuiKey_Enter, false);
    } else {
        const char* utf8 = [text UTF8String];
        if (utf8 && utf8[0] != '\0') {
            io.AddInputCharactersUTF8(utf8);
        }
    }
    if (self.onActivity) self.onActivity();
}

- (void)deleteBackward {
    if (!ImGui::GetCurrentContext()) return;
    ImGuiIO& io = ImGui::GetIO();
    io.AddKeyEvent(ImGuiKey_Backspace, true);
    io.AddKeyEvent(ImGuiKey_Backspace, false);
    if (self.onActivity) self.onActivity();
}

- (void)updatePointerWithTouch:(UITouch*)touch down:(BOOL)isDown hasDownChange:(BOOL)change {
    if (!ImGui::GetCurrentContext() || !touch) return;
    ImGuiIO& io = ImGui::GetIO();
    const CGPoint pt = [touch locationInView:self];
    io.AddMouseSourceEvent(ImGuiMouseSource_TouchScreen);
    io.AddMousePosEvent(static_cast<float>(pt.x), static_cast<float>(pt.y));
    if (change) {
        io.AddMouseButtonEvent(0, isDown ? true : false);
    }
    if (self.onActivity) self.onActivity();
}

- (void)touchesBegan:(NSSet<UITouch*>*)touches withEvent:(UIEvent*)event {
    (void)event;
    if (!_activeTouch) {
        _activeTouch = [touches anyObject];
    }
    if (_activeTouch && [touches containsObject:_activeTouch]) {
        [self updatePointerWithTouch:_activeTouch down:YES hasDownChange:YES];
    }
}

- (void)touchesMoved:(NSSet<UITouch*>*)touches withEvent:(UIEvent*)event {
    (void)event;
    if (_activeTouch && [touches containsObject:_activeTouch]) {
        [self updatePointerWithTouch:_activeTouch down:YES hasDownChange:NO];
    }
}

- (void)touchesEnded:(NSSet<UITouch*>*)touches withEvent:(UIEvent*)event {
    (void)event;
    if (_activeTouch && [touches containsObject:_activeTouch]) {
        [self updatePointerWithTouch:_activeTouch down:NO hasDownChange:YES];
        _activeTouch = nil;
    }
}

- (void)touchesCancelled:(NSSet<UITouch*>*)touches withEvent:(UIEvent*)event {
    (void)event;
    if (_activeTouch && [touches containsObject:_activeTouch]) {
        // Move pointer off-screen before release so system edge swipes never trigger an accidental click.
        if (ImGui::GetCurrentContext()) {
            ImGuiIO& io = ImGui::GetIO();
            io.AddMouseSourceEvent(ImGuiMouseSource_TouchScreen);
            io.AddMousePosEvent(-FLT_MAX, -FLT_MAX);
            io.AddMouseButtonEvent(0, false);
        }
        _activeTouch = nil;
    }
}

@end

@interface MTViewController : UIViewController <MTKViewDelegate>
- (void)persistAppState;
- (void)setRenderingPaused:(BOOL)paused;
@end

@implementation MTViewController {
    MTMetalView* _mtkView;
    id<MTLCommandQueue> _commandQueue;
    std::unique_ptr<mt::AppController> _app;
    std::filesystem::path _assetRoot;
    std::filesystem::path _userdataRoot;
    float _appliedUserScale;
    float _appliedRasterScale;
    bool _lastOsDark;
    bool _lastPaletteDark;
    int _activeAnimFrames;
    CGFloat _keyboardOverlap;
    std::chrono::steady_clock::time_point _lastFrameTime;
    bool _hasLastFrameTime;
}

- (void)loadView {
    id<MTLDevice> device = MTLCreateSystemDefaultDevice();
    _mtkView = [[MTMetalView alloc] initWithFrame:CGRectZero device:device];
    _mtkView.autoresizingMask = UIViewAutoresizingFlexibleWidth | UIViewAutoresizingFlexibleHeight;
    _mtkView.autoResizeDrawable = YES;
    _mtkView.colorPixelFormat = MTLPixelFormatBGRA8Unorm;
    _mtkView.depthStencilPixelFormat = MTLPixelFormatInvalid;
    _mtkView.preferredFramesPerSecond = 60;
    // Keep rendering paused until ImGui & Metal device objects finish initializing in viewDidLoad.
    _mtkView.paused = YES;
    _mtkView.delegate = self;
    self.view = _mtkView;
}

- (void)viewDidLoad {
    [super viewDidLoad];

    _assetRoot = nsstring_to_path([NSBundle mainBundle].resourcePath);
    _userdataRoot = resolve_ios_userdata_root(_assetRoot);

    std::error_code ec;
    std::filesystem::create_directories(_userdataRoot / "personal_kb", ec);
    std::filesystem::create_directories(_userdataRoot / "puzzles", ec);

    try {
        _app = std::make_unique<mt::AppController>(_assetRoot, _userdataRoot);
        _app->initialize();
    } catch (const std::exception& ex) {
        mt::ui::append_crash_log(_userdataRoot, std::string("[Fatal] App initialize failed: ") + ex.what());
        return;
    }

    if (!_mtkView.device) {
        mt::ui::append_crash_log(_userdataRoot, "[Metal] MTLCreateSystemDefaultDevice returned nil");
        return;
    }

    _commandQueue = [_mtkView.device newCommandQueue];
    _activeAnimFrames = 45;
    _keyboardOverlap = 0.0;
    _hasLastFrameTime = false;

    __weak MTViewController* weakSelf = self;
    _mtkView.onActivity = ^{
        MTViewController* strongSelf = weakSelf;
        if (strongSelf) {
            strongSelf->_activeAnimFrames = 45;
            if (strongSelf->_mtkView.preferredFramesPerSecond != 60) {
                strongSelf->_mtkView.preferredFramesPerSecond = 60;
            }
        }
    };

    NSNotificationCenter* nc = [NSNotificationCenter defaultCenter];
    [nc addObserver:self selector:@selector(keyboardWillChangeFrame:) name:UIKeyboardWillChangeFrameNotification object:nil];
    [nc addObserver:self selector:@selector(keyboardWillHide:) name:UIKeyboardWillHideNotification object:nil];

    IMGUI_CHECKVERSION();
    ImGui::CreateContext();
    ImGuiIO& io = ImGui::GetIO();
    io.IniFilename = nullptr;
    io.ConfigFlags |= ImGuiConfigFlags_IsTouchScreen;

    _appliedUserScale = _app->config().ui_scale;
    const CGFloat initialScale = (self.traitCollection.displayScale > 0.0) ? self.traitCollection.displayScale : 2.0;
    _appliedRasterScale = std::clamp(static_cast<float>(initialScale), 1.0f, 3.0f);
    _lastOsDark = (self.traitCollection.userInterfaceStyle != UIUserInterfaceStyleLight);

    mt::ui::initialize_host_theme_and_fonts(
        *_app, _appliedUserScale, _lastOsDark, mt::ui::FontProfile::MobileRetina, _appliedRasterScale);
    _lastPaletteDark = mt::ui::palette().is_dark;
    [self setNeedsStatusBarAppearanceUpdate];

    ImGui_ImplMetal_Init(_mtkView.device);
    ImGui_ImplMetal_CreateDeviceObjects(_mtkView.device);
    mt::ui::release_cpu_font_buffers(io);

    _mtkView.paused = NO;
}

- (UIStatusBarStyle)preferredStatusBarStyle {
    return _lastPaletteDark ? UIStatusBarStyleLightContent : UIStatusBarStyleDarkContent;
}

- (void)dealloc {
    [[NSNotificationCenter defaultCenter] removeObserver:self];
    if (_app) {
        _app->cancel_ai();
        _app->persist_state();
    }
    if (ImGui::GetCurrentContext()) {
        ImGui_ImplMetal_Shutdown();
        ImGui::DestroyContext();
    }
}

- (void)persistAppState {
    if (_app) {
        _app->persist_state();
    }
}

- (void)setRenderingPaused:(BOOL)paused {
    if (!_mtkView) return;
    _mtkView.paused = paused;
    if (!paused) {
        _hasLastFrameTime = false;
        _activeAnimFrames = 45;
        _mtkView.preferredFramesPerSecond = 60;
    }
}

- (void)keyboardWillChangeFrame:(NSNotification*)note {
    if (!self.view.window) return;
    NSValue* rectVal = note.userInfo[UIKeyboardFrameEndUserInfoKey];
    if (!rectVal) return;
    const CGRect kbScreen = [rectVal CGRectValue];
    const CGRect kbWindow = [self.view.window convertRect:kbScreen fromWindow:nil];
    const CGRect kbView = [self.view convertRect:kbWindow fromView:nil];
    _keyboardOverlap = std::max(0.0, static_cast<double>(CGRectGetMaxY(self.view.bounds) - CGRectGetMinY(kbView)));
    _activeAnimFrames = 30;
}

- (void)keyboardWillHide:(NSNotification*)note {
    (void)note;
    _keyboardOverlap = 0.0;
    _activeAnimFrames = 30;
}

- (void)traitCollectionDidChange:(UITraitCollection*)previousTraitCollection {
    [super traitCollectionDidChange:previousTraitCollection];
    if (!_app) return;
    const bool osDark = (self.traitCollection.userInterfaceStyle != UIUserInterfaceStyleLight);
    if (osDark != _lastOsDark) {
        _lastOsDark = osDark;
        mt::ui::set_system_dark_mode(osDark);
        if (_app->config().theme_id == "stealth") {
            mt::ui::apply_stealth_config(_app->config().stealth);
            mt::ui::apply_game_theme();
        }
        _activeAnimFrames = 30;
    }
}

- (void)mtkView:(MTKView*)view drawableSizeWillChange:(CGSize)size {
    (void)view;
    (void)size;
    _activeAnimFrames = 30;
}

- (void)drawInMTKView:(MTKView*)view {
    if (!_app || !_commandQueue || !ImGui::GetCurrentContext()) return;
    // Never submit Metal GPU work while backgrounded; iOS kills apps touching Metal in background.
    if ([UIApplication sharedApplication].applicationState == UIApplicationStateBackground) return;

    if (view.window && view.window.windowScene && view.window.windowScene.screen) {
        const CGFloat nativeScale = view.window.windowScene.screen.scale;
        if (nativeScale > 0.0 && std::abs(view.contentScaleFactor - nativeScale) > 0.01) {
            view.contentScaleFactor = nativeScale;
        }
    }

    const CGSize boundsSize = view.bounds.size;
    const CGSize drawableSize = view.drawableSize;
    if (boundsSize.width <= 0.0 || boundsSize.height <= 0.0 || drawableSize.width <= 0.0 || drawableSize.height <= 0.0) {
        return;
    }

    @autoreleasepool {
        try {
            ImGuiIO& io = ImGui::GetIO();
            const auto now = std::chrono::steady_clock::now();
            if (_hasLastFrameTime) {
                const float dt = std::chrono::duration<float>(now - _lastFrameTime).count();
                io.DeltaTime = std::clamp(dt, 1.0f / 240.0f, 0.1f);
            } else {
                io.DeltaTime = 1.0f / 60.0f;
                _hasLastFrameTime = true;
            }
            _lastFrameTime = now;

            const float fbScale = std::clamp(static_cast<float>(drawableSize.width / boundsSize.width), 1.0f, 3.0f);
            io.DisplaySize = ImVec2(static_cast<float>(boundsSize.width), static_cast<float>(boundsSize.height));
            io.DisplayFramebufferScale = ImVec2(
                static_cast<float>(drawableSize.width / boundsSize.width),
                static_cast<float>(drawableSize.height / boundsSize.height));

            // MobileRetina avoids external directory scanning, so ui_scale or framebuffer scale changes rebuild fonts.
            if (std::abs(_app->config().ui_scale - _appliedUserScale) > 0.01f ||
                std::abs(fbScale - _appliedRasterScale) > 0.1f) {
                _appliedUserScale = _app->config().ui_scale;
                _appliedRasterScale = fbScale;
                ImGui_ImplMetal_DestroyFontsTexture();
                mt::ui::load_chinese_fonts(_appliedUserScale,
                                           mt::ui::collect_kb_scan_dirs(*_app),
                                           _assetRoot / "data" / "fonts",
                                           mt::ui::FontProfile::MobileRetina,
                                           _appliedRasterScale);
                mt::ui::apply_game_theme();
                ImGui_ImplMetal_CreateFontsTexture(_mtkView.device);
                mt::ui::release_cpu_font_buffers(io);
                _activeAnimFrames = 30;
            }

            MTLRenderPassDescriptor* passDesc = view.currentRenderPassDescriptor;
            id<CAMetalDrawable> drawable = view.currentDrawable;
            if (!passDesc || !drawable) return;

            const auto& bg = mt::ui::palette().felt_bg;
            passDesc.colorAttachments[0].clearColor = MTLClearColorMake(bg.x, bg.y, bg.z, bg.w);
            passDesc.colorAttachments[0].loadAction = MTLLoadActionClear;

            ImGui_ImplMetal_NewFrame(passDesc);
            ImGui::NewFrame();

            const UIEdgeInsets ei = view.safeAreaInsets;
            const mt::ui::SafeInsets safeInsets{
                static_cast<float>(ei.top),
                static_cast<float>(std::max(ei.bottom, _keyboardOverlap)),
                static_cast<float>(ei.left),
                static_cast<float>(ei.right)
            };
            mt::ui::render_app_frame(*_app, 1.0f, safeInsets);

            if (mt::ui::palette().is_dark != _lastPaletteDark) {
                _lastPaletteDark = mt::ui::palette().is_dark;
                [self setNeedsStatusBarAppearanceUpdate];
            }

            const BOOL wantInput = io.WantTextInput ? YES : NO;
            if (wantInput != _mtkView.textInputWanted) {
                _mtkView.textInputWanted = wantInput;
                if (wantInput && ![_mtkView isFirstResponder]) {
                    [_mtkView becomeFirstResponder];
                } else if (!wantInput && [_mtkView isFirstResponder]) {
                    [_mtkView resignFirstResponder];
                }
            }

            ImGui::Render();
            ImDrawData* drawData = ImGui::GetDrawData();
            id<MTLCommandBuffer> commandBuffer = [_commandQueue commandBuffer];
            id<MTLRenderCommandEncoder> renderEncoder = [commandBuffer renderCommandEncoderWithDescriptor:passDesc];
            if (drawData && drawData->TotalVtxCount > 0 && drawData->TotalIdxCount > 0) {
                ImGui_ImplMetal_RenderDrawData(drawData, commandBuffer, renderEncoder);
            }

            [renderEncoder endEncoding];
            [commandBuffer presentDrawable:drawable];
            [commandBuffer commit];

            if (_app->ai_coach().is_streaming() || _mtkView.textInputWanted) {
                _activeAnimFrames = 30;
            } else if (_activeAnimFrames > 0) {
                --_activeAnimFrames;
            }
            const NSInteger targetFps = (_activeAnimFrames > 0) ? 60 : 10;
            if (_mtkView.preferredFramesPerSecond != targetFps) {
                _mtkView.preferredFramesPerSecond = targetFps;
            }
        } catch (const std::exception& ex) {
            mt::ui::append_crash_log(_userdataRoot, std::string("[CXX] Unhandled frame exception: ") + ex.what(), _app.get());
        }
    }
}

@end

@interface MTSceneDelegate : UIResponder <UIWindowSceneDelegate>
@property (nonatomic, strong) UIWindow* window;
@property (nonatomic, strong) MTViewController* rootController;
@end

@implementation MTSceneDelegate

- (void)scene:(UIScene*)scene willConnectToSession:(UISceneSession*)session options:(UISceneConnectionOptions*)connectionOptions {
    (void)session;
    (void)connectionOptions;
    if (![scene isKindOfClass:[UIWindowScene class]]) return;
    UIWindowScene* windowScene = (UIWindowScene*)scene;
    self.window = [[UIWindow alloc] initWithWindowScene:windowScene];
    self.rootController = [[MTViewController alloc] init];
    self.window.rootViewController = self.rootController;
    [self.window makeKeyAndVisible];
}

- (void)sceneDidDisconnect:(UIScene*)scene {
    (void)scene;
    [self.rootController setRenderingPaused:YES];
    [self.rootController persistAppState];
}

- (void)sceneDidBecomeActive:(UIScene*)scene {
    (void)scene;
    [self.rootController setRenderingPaused:NO];
}

- (void)sceneWillResignActive:(UIScene*)scene {
    (void)scene;
    [self.rootController setRenderingPaused:YES];
    [self.rootController persistAppState];
}

- (void)sceneWillEnterForeground:(UIScene*)scene {
    (void)scene;
    [self.rootController setRenderingPaused:NO];
}

- (void)sceneDidEnterBackground:(UIScene*)scene {
    (void)scene;
    [self.rootController setRenderingPaused:YES];
    [self.rootController persistAppState];
}

@end

@interface MTAppDelegate : UIResponder <UIApplicationDelegate>
@end

@implementation MTAppDelegate

- (UISceneConfiguration*)application:(UIApplication*)application
    configurationForConnectingSceneSession:(UISceneSession*)connectingSceneSession
                                   options:(UISceneConnectionOptions*)options {
    (void)application;
    (void)options;
    UISceneConfiguration* cfg = [[UISceneConfiguration alloc] initWithName:@"Default Configuration"
                                                              sessionRole:connectingSceneSession.role];
    cfg.delegateClass = [MTSceneDelegate class];
    return cfg;
}

- (void)applicationWillTerminate:(UIApplication*)application {
    (void)application;
}

@end

int main(int argc, char* argv[]) {
    @autoreleasepool {
        NSSetUncaughtExceptionHandler(&uncaught_objc_exception_handler);
        return UIApplicationMain(argc, argv, nil, NSStringFromClass([MTAppDelegate class]));
    }
}
