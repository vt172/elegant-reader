// The Mac app: a window showing the page, over the Python server it runs.
// Built by make_app.sh. The server does all the work.
import Cocoa
import WebKit

final class App: NSObject, NSApplicationDelegate, WKUIDelegate, WKNavigationDelegate {
    // what happened, for when something goes wrong
    let log = FileManager.default.homeDirectoryForCurrentUser.appendingPathComponent(".elegant-reader/app.log")
    var window: NSWindow!
    var web: WKWebView!
    let server = Process()
    var output = ""
    var shown = false

    func applicationDidFinishLaunching(_ note: Notification) {
        NSApp.mainMenu = menu()
        window = NSWindow(contentRect: NSRect(x: 0, y: 0, width: 960, height: 760),
                          styleMask: [.titled, .closable, .miniaturizable, .resizable],
                          backing: .buffered, defer: false)
        window.title = "Elegant Reader"
        window.isReleasedWhenClosed = false
        web = WKWebView(frame: window.contentLayoutRect)
        web.uiDelegate = self
        web.navigationDelegate = self
        window.contentView = web
        window.center()
        window.setFrameAutosaveName("main")
        window.makeKeyAndOrderFront(nil)
        NSApp.activate(ignoringOtherApps: true)
        start()
    }

    func note(_ text: String) {
        guard let handle = try? FileHandle(forWritingTo: log) else { return }
        _ = try? handle.seekToEnd()
        try? handle.write(contentsOf: Data(text.utf8))
        try? handle.close()
    }

    func webView(_ web: WKWebView, didFinish navigation: WKNavigation!) { note("window: page loaded\n") }

    func start() {
        try? FileManager.default.createDirectory(at: log.deletingLastPathComponent(), withIntermediateDirectories: true,
                                                 attributes: [.posixPermissions: 0o700])
        FileManager.default.createFile(atPath: log.path, contents: nil, attributes: [.posixPermissions: 0o600])
        let files = Bundle.main.resourceURL!
        var env = ProcessInfo.processInfo.environment
        env["ER_NO_BROWSER"] = "1"
        let arm = "/opt/homebrew/lib/libmtp.dylib"
        env["ER_LIBMTP"] = FileManager.default.fileExists(atPath: arm) ? arm : "/usr/local/lib/libmtp.dylib"
        server.executableURL = URL(fileURLWithPath: "/usr/bin/python3")
        server.arguments = ["-B", "-u", "er_app.py"]
        server.currentDirectoryURL = files
        server.environment = env
        let pipe = Pipe()
        server.standardOutput = pipe
        server.standardError = pipe
        pipe.fileHandleForReading.readabilityHandler = { [weak self] handle in
            let data = handle.availableData
            if data.isEmpty { handle.readabilityHandler = nil; return }
            DispatchQueue.main.async { self?.read(String(decoding: data, as: UTF8.self)) }
        }
        // the page's Quit button stops the server: leave with it
        server.terminationHandler = { [weak self] _ in
            DispatchQueue.main.asyncAfter(deadline: .now() + 0.3) { self?.serverGone() }
        }
        do { try server.run() } catch { fail(error.localizedDescription) }
    }

    /// The server prints its address once it is ready.
    func read(_ text: String) {
        note(text)
        guard !shown else { return }
        output += text
        for line in output.split(separator: "\n", omittingEmptySubsequences: true).dropLast(output.hasSuffix("\n") ? 0 : 1)
        where line.hasPrefix("http://127.0.0.1:") {
            if let url = URL(string: String(line)) { shown = true; web.load(URLRequest(url: url)) }
        }
    }

    func serverGone() {
        if !shown { fail(output.isEmpty ? "It stopped while starting." : output) }
        NSApp.terminate(nil)
    }

    func fail(_ message: String) {
        let alert = NSAlert()
        alert.messageText = "Elegant Reader could not start"
        alert.informativeText = message
        alert.runModal()
        exit(1)
    }

    func applicationShouldTerminateAfterLastWindowClosed(_ app: NSApplication) -> Bool { true }

    // closing while books are on their way, or changes unsent, asks first
    func applicationShouldTerminate(_ app: NSApplication) -> NSApplication.TerminateReply {
        guard shown, server.isRunning else { return .terminateNow }
        web.evaluateJavaScript("busy || dirty") { result, _ in
            let leave = (result as? Bool) != true
                || self.ask("Quit now?", "Changes not yet sent to the Kindle will be lost.")
            if !leave { self.window.makeKeyAndOrderFront(nil) }
            app.reply(toApplicationShouldTerminate: leave)
        }
        return .terminateLater
    }

    func applicationWillTerminate(_ note: Notification) {
        if server.isRunning {
            server.terminationHandler = nil
            server.interrupt()          // lets it release the Kindle properly
            server.waitUntilExit()
        }
    }

    func ask(_ title: String, _ text: String) -> Bool {
        let alert = NSAlert()
        alert.messageText = title
        alert.informativeText = text
        alert.addButton(withTitle: "OK")
        alert.addButton(withTitle: "Cancel")
        return alert.runModal() == .alertFirstButtonReturn
    }

    // a web view shows neither questions nor file windows unless its owner does
    func webView(_ web: WKWebView, runJavaScriptConfirmPanelWithMessage message: String,
                 initiatedByFrame frame: WKFrameInfo, completionHandler: @escaping (Bool) -> Void) {
        completionHandler(ask("Elegant Reader", message))
    }

    func webView(_ web: WKWebView, runOpenPanelWith parameters: WKOpenPanelParameters,
                 initiatedByFrame frame: WKFrameInfo, completionHandler: @escaping ([URL]?) -> Void) {
        let panel = NSOpenPanel()
        panel.allowsMultipleSelection = parameters.allowsMultipleSelection
        panel.beginSheetModal(for: window) { completionHandler($0 == .OK ? panel.urls : nil) }
    }

    func menu() -> NSMenu {
        let bar = NSMenu()
        func add(_ title: String, _ items: [(String, Selector, String)]) {
            let sub = NSMenu(title: title)
            for (name, action, key) in items { sub.addItem(withTitle: name, action: action, keyEquivalent: key) }
            let item = NSMenuItem()
            item.submenu = sub
            bar.addItem(item)
        }
        add("Elegant Reader", [("Hide Elegant Reader", #selector(NSApplication.hide(_:)), "h"),
                               ("Quit Elegant Reader", #selector(NSApplication.terminate(_:)), "q")])
        add("Edit", [("Undo", Selector(("undo:")), "z"), ("Cut", #selector(NSText.cut(_:)), "x"),
                     ("Copy", #selector(NSText.copy(_:)), "c"), ("Paste", #selector(NSText.paste(_:)), "v"),
                     ("Select All", #selector(NSText.selectAll(_:)), "a")])
        add("Window", [("Minimize", #selector(NSWindow.performMiniaturize(_:)), "m"),
                       ("Close", #selector(NSWindow.performClose(_:)), "w")])
        return bar
    }
}

let app = NSApplication.shared
let delegate = App()
app.delegate = delegate
app.setActivationPolicy(.regular)
app.run()
