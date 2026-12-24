// Nita's Studio para iPhone y iPad: ventana, dibujo con OpenGL ES 3, toques, teclado y archivos.
#import <OpenGLES/EAGL.h>
#import <OpenGLES/ES3/gl.h>
#import <PhotosUI/PhotosUI.h>
#import <QuartzCore/QuartzCore.h>
#import <UIKit/UIKit.h>
#import <UniformTypeIdentifiers/UniformTypeIdentifiers.h>
#include "core/audio.h"
#include "core/platform.h"
#include "core/shell.h"
#include "core/util.h"
#include "ui/app.h"
#include <stdlib.h>
#include <sys/param.h>

@class StudioView, StudioController;
static __weak StudioView* g_view; static __weak StudioController* g_ctl; static std::function<void(std::string)> g_pick; static bool g_ready = false;
static NSString* ns(const std::string& s) { NSString* r = [NSString stringWithUTF8String:s.c_str()]; return r ? r : @""; }
static std::string real(NSString* p) { char b[MAXPATHLEN]; return realpath(p.fileSystemRepresentation, b) ? b : p.fileSystemRepresentation; }   // /var es un enlace a /private/var

// ---- lienzo ------------------------------------------------------------------------------------
@interface StudioView : UIView <UIKeyInput> { EAGLContext* gl; GLuint fbo, rbo; GLint w, h; CADisplayLink* link; CFTimeInterval last; NSMutableArray<UITouch*>* fingers; UIToolbar* bar; }
@property(nonatomic) BOOL editing;
@property(nonatomic) CGFloat keyboard;
@property(nonatomic) UIKeyboardType keyboardType;
@property(nonatomic) UITextAutocorrectionType autocorrectionType;
@property(nonatomic) UITextAutocapitalizationType autocapitalizationType;
@property(nonatomic) UITextSpellCheckingType spellCheckingType;
@property(nonatomic) UITextSmartQuotesType smartQuotesType;
@property(nonatomic) UITextSmartDashesType smartDashesType;
@property(nonatomic) UITextSmartInsertDeleteType smartInsertDeleteType;
- (void)run:(BOOL)on;
- (void)showKeyboard:(BOOL)on;
@end

@implementation StudioView
+ (Class)layerClass { return [CAEAGLLayer class]; }
- (instancetype)initWithFrame:(CGRect)f {
    if ((self = [super initWithFrame:f])) {
        self.multipleTouchEnabled = YES; self.contentScaleFactor = UIScreen.mainScreen.nativeScale; self.opaque = YES; fingers = [NSMutableArray array];
        self.autocorrectionType = UITextAutocorrectionTypeNo; self.autocapitalizationType = UITextAutocapitalizationTypeNone; self.spellCheckingType = UITextSpellCheckingTypeNo; self.smartQuotesType = UITextSmartQuotesTypeNo; self.smartDashesType = UITextSmartDashesTypeNo; self.smartInsertDeleteType = UITextSmartInsertDeleteTypeNo;
        CAEAGLLayer* l = (CAEAGLLayer*)self.layer; l.opaque = YES; l.drawableProperties = @{kEAGLDrawablePropertyRetainedBacking: @NO, kEAGLDrawablePropertyColorFormat: kEAGLColorFormatRGBA8};
        gl = [[EAGLContext alloc] initWithAPI:kEAGLRenderingAPIOpenGLES3]; [EAGLContext setCurrentContext:gl]; glGenFramebuffers(1, &fbo); glGenRenderbuffers(1, &rbo);
        UIHoverGestureRecognizer* hv = [[UIHoverGestureRecognizer alloc] initWithTarget:self action:@selector(hover:)]; [self addGestureRecognizer:hv];
    }
    return self;
}
- (void)layoutSubviews {
    [super layoutSubviews]; if (self.bounds.size.width < 100 || self.bounds.size.height < 100) return; [EAGLContext setCurrentContext:gl]; glBindFramebuffer(GL_FRAMEBUFFER, fbo); glBindRenderbuffer(GL_RENDERBUFFER, rbo); [gl renderbufferStorage:GL_RENDERBUFFER fromDrawable:(CAEAGLLayer*)self.layer]; glFramebufferRenderbuffer(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_RENDERBUFFER, rbo); glGetRenderbufferParameteriv(GL_RENDERBUFFER, GL_RENDERBUFFER_WIDTH, &w); glGetRenderbufferParameteriv(GL_RENDERBUFFER, GL_RENDERBUFFER_HEIGHT, &h); if (w <= 0 || h <= 0) return;
    if (!g_ready) { shellInit(w, h, (float)self.contentScaleFactor, "#version 300 es"); g_ready = true; [self run:YES]; } else shellResize(w, h);
}
- (void)run:(BOOL)on {
    if (on && !link && g_ready) { link = [CADisplayLink displayLinkWithTarget:self selector:@selector(frame:)]; link.preferredFramesPerSecond = 60; last = 0; [link addToRunLoop:NSRunLoop.mainRunLoop forMode:NSRunLoopCommonModes]; }
    if (!on && link) { [link invalidate]; link = nil; [EAGLContext setCurrentContext:gl]; glFinish(); }
}
- (void)frame:(CADisplayLink*)l {
    CFTimeInterval t = l.timestamp, dt = last > 0 ? MIN(t - last, 0.25) : 1 / 60.0; last = t; [EAGLContext setCurrentContext:gl]; glBindFramebuffer(GL_FRAMEBUFFER, fbo); shellFrame(dt); glBindRenderbuffer(GL_RENDERBUFFER, rbo); [gl presentRenderbuffer:GL_RENDERBUFFER];
}

// ---- toques ----
- (void)send:(int)act { if (!g_ready || fingers.count == 0) return; float p[4] = {0, 0, 0, 0}, off = shellOffset(); int n = (int)MIN(fingers.count, (NSUInteger)2); for (int i = 0; i < n; ++i) { CGPoint q = [fingers[(NSUInteger)i] locationInView:self]; p[i * 2] = (float)(q.x * self.contentScaleFactor); p[i * 2 + 1] = (float)(q.y * self.contentScaleFactor) + off; } touchEvent(act, n, p); }
- (void)touchesBegan:(NSSet<UITouch*>*)ts withEvent:(UIEvent*)e { for (UITouch* t in ts) { [fingers addObject:t]; if (fingers.count <= 2) [self send:0]; } }
- (void)touchesMoved:(NSSet<UITouch*>*)ts withEvent:(UIEvent*)e { [self send:1]; }
- (void)touchesEnded:(NSSet<UITouch*>*)ts withEvent:(UIEvent*)e { for (UITouch* t in ts) { NSUInteger i = [fingers indexOfObjectIdenticalTo:t]; if (i == NSNotFound) continue; if (i < 2) [self send:2]; [fingers removeObjectAtIndex:i]; } }
- (void)touchesCancelled:(NSSet<UITouch*>*)ts withEvent:(UIEvent*)e { [self send:3]; [fingers removeAllObjects]; }
- (void)hover:(UIHoverGestureRecognizer*)r { if (!g_ready || r.state == UIGestureRecognizerStateEnded) return; CGPoint q = [r locationInView:self]; ImGuiIO& io = ImGui::GetIO(); io.AddMouseSourceEvent(ImGuiMouseSource_Mouse); io.AddMousePosEvent((float)(q.x * self.contentScaleFactor), (float)(q.y * self.contentScaleFactor) + shellOffset()); }

// ---- teclado en pantalla ----
- (BOOL)canBecomeFirstResponder { return self.editing; }
- (BOOL)hasText { return YES; }
- (void)insertText:(NSString*)s { ImGuiIO& io = ImGui::GetIO(); if ([s isEqualToString:@"\n"]) { [self press:ImGuiKey_Enter]; return; } if ([s isEqualToString:@"\t"]) { [self press:ImGuiKey_Tab]; return; } io.AddInputCharactersUTF8(s.UTF8String); }
- (void)deleteBackward { [self press:ImGuiKey_Backspace]; }
- (void)press:(ImGuiKey)k { ImGuiIO& io = ImGui::GetIO(); io.AddKeyEvent(k, true); io.AddKeyEvent(k, false); }
- (UIView*)inputAccessoryView {
    if (!bar) { bar = [[UIToolbar alloc] initWithFrame:CGRectMake(0, 0, 320, 40)]; bar.items = @[[[UIBarButtonItem alloc] initWithBarButtonSystemItem:UIBarButtonSystemItemFlexibleSpace target:nil action:nil], [[UIBarButtonItem alloc] initWithBarButtonSystemItem:UIBarButtonSystemItemDone target:self action:@selector(done)]]; } return bar;
}
- (void)done { shellEndEdit(); }
- (void)showKeyboard:(BOOL)on { if (on) { if (self.isFirstResponder && self.keyboard <= 0) [self resignFirstResponder]; self.editing = YES; [self becomeFirstResponder]; } else { self.editing = NO; [self resignFirstResponder]; [(UIResponder*)g_ctl becomeFirstResponder]; } }
@end

// ---- ventana -------------------------------------------------------------------------------------
@interface StudioController : UIViewController <UIDocumentPickerDelegate, PHPickerViewControllerDelegate> { StudioView* view_; }
- (void)pick:(NSString*)mime;
- (void)share:(NSString*)path;
- (void)active:(BOOL)on;
@end

@implementation StudioController
- (void)viewDidLoad {
    [super viewDidLoad]; self.view.backgroundColor = UIColor.blackColor; view_ = [[StudioView alloc] initWithFrame:CGRectZero]; g_view = view_; g_ctl = self; [self.view addSubview:view_];
    [NSNotificationCenter.defaultCenter addObserver:self selector:@selector(keyboard:) name:UIKeyboardWillChangeFrameNotification object:nil]; [NSNotificationCenter.defaultCenter addObserver:self selector:@selector(keyboardOff:) name:UIKeyboardWillHideNotification object:nil];
}
- (void)viewDidLayoutSubviews { [super viewDidLayoutSubviews]; UIEdgeInsets s = self.view.safeAreaInsets; CGRect b = self.view.bounds; view_.frame = CGRectMake(s.left, 0, b.size.width - s.left - s.right, b.size.height); }   // la muesca no tapa nada
- (void)viewSafeAreaInsetsDidChange { [super viewSafeAreaInsetsDidChange]; [self.view setNeedsLayout]; }
- (void)viewDidAppear:(BOOL)a { [super viewDidAppear:a]; [self becomeFirstResponder]; }
- (BOOL)canBecomeFirstResponder { return YES; }
- (BOOL)prefersStatusBarHidden { return YES; }
- (BOOL)prefersHomeIndicatorAutoHidden { return YES; }
- (UIRectEdge)preferredScreenEdgesDeferringSystemGestures { return UIRectEdgeAll; }
- (UIInterfaceOrientationMask)supportedInterfaceOrientations { return UIInterfaceOrientationMaskLandscape; }
- (void)active:(BOOL)on {
    [view_ run:on]; if (!g_ready) return; if (on) { audio::pauseDevice(false); explorerRefresh(); if (!app.mod()) { scanMods(); } else inspectMod(*app.mod()); } else { audio::pauseDevice(true); saveSettings(); }
}
- (void)keyboard:(NSNotification*)n { CGRect r = [self.view convertRect:[n.userInfo[UIKeyboardFrameEndUserInfoKey] CGRectValue] fromView:nil]; CGFloat k = MAX(0, CGRectGetMaxY(self.view.bounds) - CGRectGetMinY(r)); view_.keyboard = k; if (g_ready) shellKeyboard((int)(k * view_.contentScaleFactor)); }
- (void)keyboardOff:(NSNotification*)n { view_.keyboard = 0; if (g_ready) shellKeyboard(0); }

// ---- teclado físico ----
- (BOOL)key:(UIPress*)p down:(BOOL)down {
    UIKey* k = p.key; if (!k || !g_ready) return NO; long c = (long)k.keyCode; ImGuiIO& io = ImGui::GetIO(); UIKeyModifierFlags m = k.modifierFlags; io.AddKeyEvent(ImGuiMod_Ctrl, (m & UIKeyModifierControl) != 0); io.AddKeyEvent(ImGuiMod_Super, (m & UIKeyModifierCommand) != 0); io.AddKeyEvent(ImGuiMod_Shift, (m & UIKeyModifierShift) != 0); io.AddKeyEvent(ImGuiMod_Alt, (m & UIKeyModifierAlternate) != 0);
    ImGuiKey q = ImGuiKey_None; bool plain = true; if (c >= 0x04 && c <= 0x1D) q = (ImGuiKey)(ImGuiKey_A + (c - 0x04)); else if (c >= 0x1E && c <= 0x26) q = (ImGuiKey)(ImGuiKey_1 + (c - 0x1E)); else if (c == 0x27) q = ImGuiKey_0; else if (c == 0x2C) q = ImGuiKey_Space; else if (c == 0x28) q = ImGuiKey_Enter; else if (c == 0x2A) q = ImGuiKey_Backspace; else if (c == 0x2B) q = ImGuiKey_Tab;
    else { plain = false; switch (c) { case 0x29: q = ImGuiKey_Escape; break; case 0x4F: q = ImGuiKey_RightArrow; break; case 0x50: q = ImGuiKey_LeftArrow; break; case 0x51: q = ImGuiKey_DownArrow; break; case 0x52: q = ImGuiKey_UpArrow; break; case 0x4C: q = ImGuiKey_Delete; break; case 0x4A: q = ImGuiKey_Home; break; case 0x4D: q = ImGuiKey_End; break; case 0x4B: q = ImGuiKey_PageUp; break; case 0x4E: q = ImGuiKey_PageDown; break; default: break; } }
    if (q == ImGuiKey_None) return NO; if (view_.editing && plain && !(m & (UIKeyModifierControl | UIKeyModifierCommand))) return NO;   // lo escribe insertText
    io.AddKeyEvent(q, down); return YES;
}
- (void)pressesBegan:(NSSet<UIPress*>*)ps withEvent:(UIPressesEvent*)e { BOOL all = YES; for (UIPress* p in ps) all = [self key:p down:YES] && all; if (!all) [super pressesBegan:ps withEvent:e]; }
- (void)pressesEnded:(NSSet<UIPress*>*)ps withEvent:(UIPressesEvent*)e { BOOL all = YES; for (UIPress* p in ps) all = [self key:p down:NO] && all; if (!all) [super pressesEnded:ps withEvent:e]; }
- (void)pressesCancelled:(NSSet<UIPress*>*)ps withEvent:(UIPressesEvent*)e { for (UIPress* p in ps) [self key:p down:NO]; [super pressesCancelled:ps withEvent:e]; }

// ---- elegir archivos ----
static void picked(std::string p) { dispatch_async(dispatch_get_main_queue(), ^{ auto f = std::move(g_pick); g_pick = nullptr; if (f) f(p); }); }
static NSURL* pickDir() { NSURL* d = [[NSURL fileURLWithPath:ns(plat::paths.cache)] URLByAppendingPathComponent:NSUUID.UUID.UUIDString]; [NSFileManager.defaultManager createDirectoryAtURL:d withIntermediateDirectories:YES attributes:nil error:nil]; return d; }
- (void)pick:(NSString*)mime {
    BOOL img = [mime hasPrefix:@"image"], vid = [mime hasPrefix:@"video"]; if (!img && !vid) { [self pickDocument:mime]; return; }
    UIAlertController* a = [UIAlertController alertControllerWithTitle:@"¿De dónde lo tomo?" message:nil preferredStyle:UIAlertControllerStyleAlert];
    [a addAction:[UIAlertAction actionWithTitle:@"Archivos" style:UIAlertActionStyleDefault handler:^(UIAlertAction* x) { [self pickDocument:mime]; }]];
    [a addAction:[UIAlertAction actionWithTitle:@"Fotos" style:UIAlertActionStyleDefault handler:^(UIAlertAction* x) { PHPickerConfiguration* c = [[PHPickerConfiguration alloc] init]; c.filter = img ? PHPickerFilter.imagesFilter : PHPickerFilter.videosFilter; c.selectionLimit = 1; c.preferredAssetRepresentationMode = PHPickerConfigurationAssetRepresentationModeCompatible; PHPickerViewController* v = [[PHPickerViewController alloc] initWithConfiguration:c]; v.delegate = self; v.modalInPresentation = YES; [self presentViewController:v animated:YES completion:nil]; }]];
    [a addAction:[UIAlertAction actionWithTitle:@"Cancelar" style:UIAlertActionStyleCancel handler:^(UIAlertAction* x) { picked(""); }]]; [self presentViewController:a animated:YES completion:nil];
}
- (void)pickDocument:(NSString*)mime {
    BOOL dir = [mime isEqualToString:@"folder"]; NSArray<UTType*>* t = dir ? @[UTTypeFolder] : [mime hasPrefix:@"image"] ? @[UTTypeImage, UTTypeData] : [mime hasPrefix:@"audio"] ? @[UTTypeAudio, UTTypeData] : [mime hasPrefix:@"video"] ? @[UTTypeMovie, UTTypeVideo, UTTypeData] : @[UTTypeItem];   // UTTypeData: .t3x, .snaky, .adp...
    UIDocumentPickerViewController* v = [[UIDocumentPickerViewController alloc] initForOpeningContentTypes:t asCopy:!dir]; v.delegate = self; v.allowsMultipleSelection = NO; v.modalInPresentation = YES; [self presentViewController:v animated:YES completion:nil];
}
- (void)documentPickerWasCancelled:(UIDocumentPickerViewController*)c { picked(""); }
- (void)documentPicker:(UIDocumentPickerViewController*)c didPickDocumentsAtURLs:(NSArray<NSURL*>*)us {
    NSURL* u = us.firstObject; if (!u) { picked(""); return; } NSNumber* isDir = nil; [u getResourceValue:&isDir forKey:NSURLIsDirectoryKey error:nil]; BOOL dir = isDir.boolValue; if (dir) setStatus("Copiando la carpeta...");
    dispatch_async(dispatch_get_global_queue(QOS_CLASS_USER_INITIATED, 0), ^{
        BOOL sec = [u startAccessingSecurityScopedResource]; std::string src = real(u.path), dst; __block std::string res; bool inside = src.compare(0, plat::paths.root.size() + 1, plat::paths.root + "/") == 0;
        if (dir && inside) res = src; else { dst = dir ? uniquePath(plat::paths.root + "/" + fname(src)) : std::string(real(pickDir().path)) + "/" + fname(src); NSError* e = nil; [[[NSFileCoordinator alloc] init] coordinateReadingItemAtURL:u options:0 error:&e byAccessor:^(NSURL* x) { NSError* q = nil; if ([NSFileManager.defaultManager copyItemAtURL:x toURL:[NSURL fileURLWithPath:ns(dst)] error:&q]) res = dst; }]; }
        if (sec) [u stopAccessingSecurityScopedResource]; std::string r = res; dispatch_async(dispatch_get_main_queue(), ^{ if (r.empty()) setStatus("No se pudo copiar lo que elegiste.", true); }); picked(r);
    });
}
- (void)picker:(PHPickerViewController*)c didFinishPicking:(NSArray<PHPickerResult*>*)rs {
    [c dismissViewControllerAnimated:YES completion:nil]; NSItemProvider* p = rs.firstObject.itemProvider; if (!p) { picked(""); return; } NSString* t = [p hasItemConformingToTypeIdentifier:UTTypeMovie.identifier] ? UTTypeMovie.identifier : UTTypeImage.identifier; setStatus("Copiando...");
    [p loadFileRepresentationForTypeIdentifier:t completionHandler:^(NSURL* u, NSError* e) {   // el archivo sólo existe dentro de este bloque
        std::string r; if (u) { NSString* x = u.pathExtension.lowercaseString; if ([x isEqualToString:@"heic"] || [x isEqualToString:@"heif"]) { UIImage* m = [UIImage imageWithContentsOfFile:u.path]; NSData* d = m ? UIImagePNGRepresentation(m) : nil; NSURL* o = [pickDir() URLByAppendingPathComponent:[u.lastPathComponent.stringByDeletingPathExtension stringByAppendingPathExtension:@"png"]]; if ([d writeToURL:o atomically:YES]) r = real(o.path); } else { NSURL* o = [pickDir() URLByAppendingPathComponent:u.lastPathComponent]; if ([NSFileManager.defaultManager copyItemAtURL:u toURL:o error:nil]) r = real(o.path); } } picked(r);
    }];
}
- (void)share:(NSString*)path {
    setStatus("Preparando..."); dispatch_async(dispatch_get_global_queue(QOS_CLASS_USER_INITIATED, 0), ^{
        NSURL* u = [NSURL fileURLWithPath:path]; BOOL dir = NO; [NSFileManager.defaultManager fileExistsAtPath:path isDirectory:&dir]; __block NSURL* out = u; if (dir) { out = nil; NSError* e = nil; [[[NSFileCoordinator alloc] init] coordinateReadingItemAtURL:u options:NSFileCoordinatorReadingForUploading error:&e byAccessor:^(NSURL* z) { NSURL* o = [pickDir() URLByAppendingPathComponent:[path.lastPathComponent stringByAppendingString:@".zip"]]; if ([NSFileManager.defaultManager copyItemAtURL:z toURL:o error:nil]) out = o; }]; }
        dispatch_async(dispatch_get_main_queue(), ^{ if (!out) { setStatus("No se pudo crear el .zip.", true); return; } setStatus("Listo."); UIActivityViewController* v = [[UIActivityViewController alloc] initWithActivityItems:@[out] applicationActivities:nil]; v.popoverPresentationController.sourceView = self.view; v.popoverPresentationController.sourceRect = CGRectMake(CGRectGetMidX(self.view.bounds), 20, 1, 1); [self presentViewController:v animated:YES completion:nil]; });
    });
}
@end

// ---- lo que pide el editor -----------------------------------------------------------------------
namespace plat {
void setClipboard(const char* t) { UIPasteboard.generalPasteboard.string = ns(t ? t : ""); }
std::string getClipboard() { NSString* s = UIPasteboard.generalPasteboard.string; return s ? s.UTF8String : ""; }
void showKeyboard(bool b) { [g_view showKeyboard:b]; }
void pickFile(const char* mime, std::function<void(std::string)> done) { g_pick = std::move(done); NSString* m = ns(mime); dispatch_async(dispatch_get_main_queue(), ^{ [g_ctl pick:m]; }); }
void shareFile(const std::string& p) { NSString* s = ns(p); dispatch_async(dispatch_get_main_queue(), ^{ [g_ctl share:s]; }); }
void toast(const std::string& s) { setStatus(s); }
bool readAsset(const std::string& n, std::string& o) { return readText(paths.res + "/" + n, o); }
void quit() {}   // en iOS la app la cierra el usuario
void keepAwake(bool b) { UIApplication.sharedApplication.idleTimerDisabled = b; }
}

@interface SceneDelegate : UIResponder <UIWindowSceneDelegate>
@property(strong, nonatomic) UIWindow* window;
@end
@implementation SceneDelegate
- (void)scene:(UIScene*)s willConnectToSession:(UISceneSession*)x options:(UISceneConnectionOptions*)o { if (![s isKindOfClass:[UIWindowScene class]]) return; self.window = [[UIWindow alloc] initWithWindowScene:(UIWindowScene*)s]; self.window.rootViewController = [[StudioController alloc] init]; [self.window makeKeyAndVisible]; }
- (void)sceneDidBecomeActive:(UIScene*)s { [(StudioController*)self.window.rootViewController active:YES]; }
- (void)sceneWillResignActive:(UIScene*)s { [(StudioController*)self.window.rootViewController active:NO]; }
@end

@interface AppDelegate : UIResponder <UIApplicationDelegate>
@end
@implementation AppDelegate
- (BOOL)application:(UIApplication*)a didFinishLaunchingWithOptions:(NSDictionary*)o {
    NSFileManager* f = NSFileManager.defaultManager; NSString* docs = NSSearchPathForDirectoriesInDomains(NSDocumentDirectory, NSUserDomainMask, YES).firstObject; NSString* tmp = [NSTemporaryDirectory() stringByAppendingPathComponent:@"w"]; [f removeItemAtPath:tmp error:nil]; [f createDirectoryAtPath:tmp withIntermediateDirectories:YES attributes:nil error:nil]; [f createDirectoryAtPath:docs withIntermediateDirectories:YES attributes:nil error:nil];
    plat::paths.root = real(docs); plat::paths.cache = real(tmp); plat::paths.res = real([NSBundle.mainBundle.resourcePath stringByAppendingPathComponent:@"assets"]); setenv("TMPDIR", plat::paths.cache.c_str(), 1);
    // La carpeta no aparece en Archivos hasta que tiene algo dentro.
    BOOL any = NO; for (NSString* n in [f contentsOfDirectoryAtPath:docs error:nil]) if (![n hasPrefix:@"."]) any = YES; if (!any) [@"Pon aqui las carpetas de tus mods. Nita's Studio las muestra al abrirse.\nPut your mod folders here. Nita's Studio lists them when it opens.\n" writeToFile:[docs stringByAppendingPathComponent:@"LEEME - README.txt"] atomically:YES encoding:NSUTF8StringEncoding error:nil]; return YES;
}
@end
int main(int argc, char** argv) { @autoreleasepool { return UIApplicationMain(argc, argv, nil, NSStringFromClass([AppDelegate class])); } }
