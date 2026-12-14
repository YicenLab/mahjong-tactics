#include "app/app_controller.hpp"
#include "ui/app_frame.hpp"
#include "ui/theme.hpp"

#import <Foundation/Foundation.h>
#import <Metal/Metal.h>
#import <MetalKit/MetalKit.h>
#import <QuartzCore/QuartzCore.h>
#import <UIKit/UIKit.h>

#include <imgui.h>
#include <imgui_impl_metal.h>

#include <algorithm>
#include <chrono>
#include <cmath>
#include <exception>
#include <filesystem>
#include <fstream>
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

void write_crash_log(const std::filesystem::path& userdata_dir, const std::string& msg) {
    if (userdata_dir.empty()) return;
    std::error_code ec;
    std::filesystem::create_directories(userdata_dir, ec);
    std::ofstream ofs(userdata_dir / "crash.log", std::ios::binary | std::ios::app);
    if (ofs.is_open()) {
        ofs << msg << "\n";
    }
}

void free_cpu_font_ram(ImGuiIO& io) {
    io.Fonts->ClearInputData();
    io.Fonts->ClearTexData();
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
        self.autocorrectionType = UITextAutocorrectionTypeNo;
        self.autocapitalizationType = UITextAutocapitalizationTypeNone;
        self.spellCheckingType = UITextSpellCheckingTypeNo;
        self.returnKeyType = UIReturnKeyDone;
    }
    return self;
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
        [self updatePointerWithTouch:_activeTouch down:NO hasDownChange:YES];
        _activeTouch = nil;
    }
}

@end

@interface MTViewController : UIViewController <MTKViewDelegate>
- (void)persistAppState;
@end

@implementation MTViewController {
    MTMetalView* _mtkView;
    id<MTLCommandQueue> _commandQueue;
    std::unique_ptr<mt::AppController> _app;
    std::filesystem::path _assetRoot;
    std::filesystem::path _userdataRoot;
    float _appliedUserScale;
    uint64_t _appliedKbGen;
    bool _lastOsDark;
    int _activeAnimFrames;
    std::chrono::steady_clock::time_point _lastFrameTime;
    bool _hasLastFrameTime;
}

- (void)loadView {
    id<MTLDevice> device = MTLCreateSystemDefaultDevice();
    _mtkView = [[MTMetalView alloc] initWithFrame:UIScreen.mainScreen.bounds device:device];
    _mtkView.autoresizingMask = UIViewAutoresizingFlexibleWidth | UIViewAutoresizingFlexibleHeight;
    _mtkView.colorPixelFormat = MTLPixelFormatBGRA8Unorm;
    _mtkView.depthStencilPixelFormat = MTLPixelFormatInvalid;
    _mtkView.preferredFramesPerSecond = 60;
    _mtkView.delegate = self;
    self.view = _mtkView;
}

- (void)viewDidLoad {
    [super viewDidLoad];

    _assetRoot = nsstring_to_path([NSBundle mainBundle].resourcePath);
    NSArray<NSString*>* docs = NSSearchPathForDirectoriesInDomains(NSDocumentDirectory, NSUserDomainMask, YES);
    const std::filesystem::path docsRoot = docs.count > 0 ? nsstring_to_path(docs.firstObject) : std::filesystem::path{};
    _userdataRoot = docsRoot.empty() ? (_assetRoot / "userdata") : (docsRoot / "userdata");

    std::error_code ec;
    std::filesystem::create_directories(_userdataRoot / "personal_kb", ec);
    std::filesystem::create_directories(_userdataRoot / "puzzles", ec);

    try {
        _app = std::make_unique<mt::AppController>(_assetRoot, _userdataRoot);
        _app->initialize();
    } catch (const std::exception& ex) {
        write_crash_log(_userdataRoot, std::string("[Fatal] App initialize failed: ") + ex.what());
        return;
    }

    if (!_mtkView.device) {
        write_crash_log(_userdataRoot, "[Metal] MTLCreateSystemDefaultDevice returned nil");
        return;
    }

    _commandQueue = [_mtkView.device newCommandQueue];
    _activeAnimFrames = 45;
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

    IMGUI_CHECKVERSION();
    ImGui::CreateContext();
    ImGuiIO& io = ImGui::GetIO();
    io.IniFilename = nullptr;
    io.ConfigFlags |= ImGuiConfigFlags_IsTouchScreen;

    _appliedUserScale = _app->config().ui_scale;
    _appliedKbGen = _app->kb_generation();
    _lastOsDark = (self.traitCollection.userInterfaceStyle != UIUserInterfaceStyleLight);

    mt::ui::set_system_dark_mode(_lastOsDark);
    mt::ui::apply_stealth_config(_app->config().stealth);
    mt::ui::set_theme(_app->config().theme_id);
    mt::ui::load_chinese_fonts(_appliedUserScale,
                               mt::ui::collect_kb_scan_dirs(*_app),
                               _assetRoot / "data" / "fonts",
                               mt::ui::FontProfile::Mobile4096);
    mt::ui::apply_game_theme();

    ImGui_ImplMetal_Init(_mtkView.device);
    ImGui_ImplMetal_CreateDeviceObjects(_mtkView.device);
    free_cpu_font_ram(io);
}

- (void)dealloc {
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

    const CGSize boundsSize = view.bounds.size;
    const CGSize drawableSize = view.drawableSize;
    if (boundsSize.width <= 0.0 || boundsSize.height <= 0.0 || drawableSize.width <= 0.0 || drawableSize.height <= 0.0) {
        return;
    }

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

    io.DisplaySize = ImVec2(static_cast<float>(boundsSize.width), static_cast<float>(boundsSize.height));
    io.DisplayFramebufferScale = ImVec2(
        static_cast<float>(drawableSize.width / boundsSize.width),
        static_cast<float>(drawableSize.height / boundsSize.height));

    const bool scaleChanged = std::abs(_app->config().ui_scale - _appliedUserScale) > 0.01f;
    if (scaleChanged || _app->kb_generation() != _appliedKbGen) {
        _appliedUserScale = _app->config().ui_scale;
        _appliedKbGen = _app->kb_generation();
        ImGui_ImplMetal_DestroyFontsTexture();
        mt::ui::load_chinese_fonts(_appliedUserScale,
                                   mt::ui::collect_kb_scan_dirs(*_app),
                                   _assetRoot / "data" / "fonts",
                                   mt::ui::FontProfile::Mobile4096);
        mt::ui::apply_game_theme();
        ImGui_ImplMetal_CreateFontsTexture(_mtkView.device);
        free_cpu_font_ram(io);
        _activeAnimFrames = 30;
    }

    MTLRenderPassDescriptor* passDesc = view.currentRenderPassDescriptor;
    id<CAMetalDrawable> drawable = view.currentDrawable;
    if (!passDesc || !drawable) return;

    const auto& bg = mt::ui::palette().felt_bg;
    passDesc.colorAttachments[0].clearColor = MTLClearColorMake(bg.x, bg.y, bg.z, bg.w);
    passDesc.colorAttachments[0].loadAction = MTLLoadActionClear;

    id<MTLCommandBuffer> commandBuffer = [_commandQueue commandBuffer];
    id<MTLRenderCommandEncoder> renderEncoder = [commandBuffer renderCommandEncoderWithDescriptor:passDesc];

    ImGui_ImplMetal_NewFrame(passDesc);
    ImGui::NewFrame();

    const UIEdgeInsets ei = view.safeAreaInsets;
    const mt::ui::SafeInsets safeInsets{
        static_cast<float>(ei.top),
        static_cast<float>(ei.bottom),
        static_cast<float>(ei.left),
        static_cast<float>(ei.right)
    };
    mt::ui::render_app_frame(*_app, 1.0f, safeInsets);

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
    ImGui_ImplMetal_RenderDrawData(ImGui::GetDrawData(), commandBuffer, renderEncoder);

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
}

@end

@interface MTAppDelegate : UIResponder <UIApplicationDelegate>
@property (nonatomic, strong) UIWindow* window;
@property (nonatomic, strong) MTViewController* rootController;
@end

@implementation MTAppDelegate

- (BOOL)application:(UIApplication*)application didFinishLaunchingWithOptions:(NSDictionary*)launchOptions {
    (void)application;
    (void)launchOptions;
    self.window = [[UIWindow alloc] initWithFrame:UIScreen.mainScreen.bounds];
    self.rootController = [[MTViewController alloc] init];
    self.window.rootViewController = self.rootController;
    [self.window makeKeyAndVisible];
    return YES;
}

- (void)applicationWillResignActive:(UIApplication*)application {
    (void)application;
    [self.rootController persistAppState];
}

- (void)applicationDidEnterBackground:(UIApplication*)application {
    (void)application;
    [self.rootController persistAppState];
}

- (void)applicationWillTerminate:(UIApplication*)application {
    (void)application;
    [self.rootController persistAppState];
}

@end

int main(int argc, char* argv[]) {
    @autoreleasepool {
        return UIApplicationMain(argc, argv, nil, NSStringFromClass([MTAppDelegate class]));
    }
}
