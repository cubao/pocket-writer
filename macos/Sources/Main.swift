import AppKit
import Foundation

@main @MainActor final class Application: NSObject, NSApplicationDelegate {
    private var controller: WindowController?
    private let args = Array(CommandLine.arguments.dropFirst())

    static func main() {
        let app = NSApplication.shared
        let delegate = Application()
        let snapshot = delegate.args.first == "--snapshot"
        app.setActivationPolicy(snapshot ? .prohibited : .regular)
        app.delegate = delegate
        withExtendedLifetime(delegate) { app.run() }
    }

    func applicationDidFinishLaunching(_ notification: Notification) {
        let root = WindowController(preferences: args.first == "--snapshot" ? nil : .standard)
        controller = root
        if args.first == "--snapshot" {
            guard args.count == 2 else { exit(2) }
            do {
                let target = URL(fileURLWithPath: args[1])
                try snapshot(root, to: target.appendingPathComponent("window.png"))
                root.radio.setDvorak(true)
                try snapshot(root, to: target.appendingPathComponent("dvorak.png"))
                exit(0)
            } catch {
                print("Unable to render window: \(error)")
                exit(1)
            }
        }
        let menu = NSMenu()
        let appItem = menu.addItem(withTitle: "Pocket Keys", action: nil, keyEquivalent: "")
        let appMenu = NSMenu()
        appMenu.addItem(withTitle: "关于 Pocket Keys", action: #selector(NSApplication.orderFrontStandardAboutPanel(_:)),
                        keyEquivalent: "")
        appMenu.addItem(.separator())
        appMenu.addItem(withTitle: "隐藏 Pocket Keys", action: #selector(NSApplication.hide(_:)), keyEquivalent: "h")
        appMenu.addItem(withTitle: "关闭窗口", action: #selector(NSWindow.performClose(_:)), keyEquivalent: "w")
        appMenu.addItem(withTitle: "退出 Pocket Keys", action: #selector(NSApplication.terminate(_:)), keyEquivalent: "q")
        appItem.submenu = appMenu
        NSApp.mainMenu = menu
        if args.contains("--trace-states") {
            // Lifecycle milestones only. Never record a key, peer or credential.
            root.radio.milestone = { stage in print("PocketKeys \(stage)"); fflush(stdout) }
        }
        root.window.makeKeyAndOrderFront(nil)
        if #available(macOS 14, *) { NSApp.activate() }
        else { NSApp.activate(ignoringOtherApps: true) }
        if args.contains("--advertise") { root.radio.start() }
    }

    func applicationWillResignActive(_ notification: Notification) { controller?.pause() }
    func applicationWillTerminate(_ notification: Notification) { controller?.radio.stop() }
    func applicationShouldTerminateAfterLastWindowClosed(_ sender: NSApplication) -> Bool { true }

    private func snapshot(_ root: WindowController, to url: URL) throws {
        let view = root.surface
        view.layoutSubtreeIfNeeded()
        guard let rep = view.bitmapImageRepForCachingDisplay(in: view.bounds) else { throw CocoaError(.fileWriteUnknown) }
        view.cacheDisplay(in: view.bounds, to: rep)
        guard let png = rep.representation(using: .png, properties: [:]) else { throw CocoaError(.fileWriteUnknown) }
        try png.write(to: url, options: .atomic)
    }
}
