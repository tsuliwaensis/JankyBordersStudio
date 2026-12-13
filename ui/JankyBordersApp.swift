// SPDX-License-Identifier: GPL-3.0-only
//
// Copyright (C) 2026 RHPT.
//
// This file is part of JankyBorders Studio, a front-end and fork of
// JankyBorders, and is licensed under the GNU General Public License v3.0.
// This program comes with ABSOLUTELY NO WARRANTY; see LICENSE for details.

import AppKit
import SwiftUI

// MARK: - Sidebar Navigation Destinations

enum SidebarSection: String, CaseIterable, Identifiable {
    case appearance
    case geometry
    case engine
    case filters
    case overrides
    case presets
    case daemon

    var id: String { rawValue }

    var title: String {
        switch self {
        case .appearance: return "Colors & Glow"
        case .geometry: return "Style & Motion"
        case .engine: return "Engine & Focus"
        case .filters: return "App Filters"
        case .overrides: return "Window Overrides"
        case .presets: return "Presets & Config"
        case .daemon: return "Daemon & Login"
        }
    }

    var symbol: String {
        switch self {
        case .appearance: return "paintbrush.pointed"
        case .geometry: return "squareshape.dotted.squareshape"
        case .engine: return "cpu"
        case .filters: return "line.3.horizontal.decrease.circle"
        case .overrides: return "macwindow.on.rectangle"
        case .presets: return "sparkles.rectangle.stack"
        case .daemon: return "bolt.horizontal.circle"
        }
    }

    var shortcutNumber: String {
        switch self {
        case .appearance: return "⌘1"
        case .geometry: return "⌘2"
        case .engine: return "⌘3"
        case .filters: return "⌘4"
        case .overrides: return "⌘5"
        case .presets: return "⌘6"
        case .daemon: return "⌘7"
        }
    }

    var searchKeywords: [String] {
        switch self {
        case .appearance:
            return ["active_color", "inactive_color", "background_color", "color", "picker", "glow", "gradient", "solid", "2-side", "4-side", "per-side", "top", "bottom", "left", "right", "opacity", "alpha", "hex", "disable", "hide"]
        case .geometry:
            return ["style", "round", "uniform", "square", "width", "thickness", "order", "above", "below", "hidpi", "retina", "fade", "fade_duration", "transition", "smoothstep"]
        case .engine:
            return ["renderer", "layer", "cg", "coreanimation", "coregraphics", "active_only", "memory", "ax_focus", "accessibility", "protection override", "system & app protection override", "yabai", "mission control"]
        case .filters:
            return ["blacklist", "whitelist", "exclude", "include", "filter", "app", "finder", "drop"]
        case .overrides:
            return ["apply-to", "reset-override", "window", "wid", "override", "per-window"]
        case .presets:
            return ["preset", "bordersrc", "config", "export", "import", "cli", "command"]
        case .daemon:
            return ["daemon", "login", "launchagent", "startup", "start", "stop", "restart", "homebrew"]
        }
    }

    func matches(query: String) -> Bool {
        let q = query.trimmingCharacters(in: .whitespacesAndNewlines).lowercased()
        guard !q.isEmpty else { return true }
        if title.lowercased().contains(q) { return true }
        return searchKeywords.contains { $0.contains(q) }
    }
}

// MARK: - Main Studio Window View

struct ContentView: View {
    @ObservedObject var store: BordersAppStore

    @State private var selectedSection: SidebarSection = .appearance
    @State private var searchQuery: String = ""
    @AppStorage("jb.showPreviewStage") private var showPreviewStage: Bool = true
    @FocusState private var isSearchFocused: Bool

    private var filteredSections: [SidebarSection] {
        SidebarSection.allCases.filter { $0.matches(query: searchQuery) }
    }

    var body: some View {
        NavigationSplitView {
            VStack(spacing: 10) {
                // Inline Top Search Bar
                HStack(spacing: 6) {
                    Image(systemName: "magnifyingglass")
                        .font(.system(size: 12))
                        .foregroundStyle(.secondary)
                    TextField("Search options (⌘F)", text: $searchQuery)
                        .textFieldStyle(.plain)
                        .font(.system(size: 12.5))
                        .focused($isSearchFocused)
                    if !searchQuery.isEmpty {
                        Button {
                            searchQuery = ""
                        } label: {
                            Image(systemName: "xmark.circle.fill")
                                .font(.system(size: 12))
                                .foregroundStyle(.secondary)
                        }
                        .buttonStyle(.plain)
                    }
                }
                .padding(.horizontal, 9)
                .padding(.vertical, 6)
                .background(Color.primary.opacity(0.06))
                .clipShape(RoundedRectangle(cornerRadius: 7, style: .continuous))
                .padding(.horizontal, 12)
                .padding(.top, 8)

                List(selection: $selectedSection) {
                    Section("Border Configuration") {
                        ForEach([SidebarSection.appearance, .geometry, .engine, .filters, .overrides].filter { filteredSections.contains($0) }) { sec in
                            SidebarRow(section: sec)
                                .tag(sec)
                        }
                    }

                    Section("System & Profiles") {
                        ForEach([SidebarSection.presets, .daemon].filter { filteredSections.contains($0) }) { sec in
                            SidebarRow(section: sec)
                                .tag(sec)
                        }
                    }
                }
                .listStyle(.sidebar)

                // Compact Bottom Daemon Status Pill inside Sidebar
                HStack(spacing: 7) {
                    Circle()
                        .fill(daemonDotColor)
                        .frame(width: 8, height: 8)
                    Text(store.daemonState == .unverified ? store.daemonState.statusLabel : (store.daemonState.isRunning ? "Engine Active" : "Engine Stopped"))
                        .font(.system(size: 11.5, weight: .medium))
                        .foregroundStyle(.secondary)
                    Spacer()
                    if store.daemonLoginEnabled {
                        Image(systemName: "power.circle.fill")
                            .font(.system(size: 12))
                            .foregroundStyle(.green)
                            .help("Launch at Login Enabled")
                    }
                }
                .padding(.horizontal, 14)
                .padding(.vertical, 10)
            }
            .navigationSplitViewColumnWidth(min: 205, ideal: 225, max: 260)
        } detail: {
            ZStack(alignment: .bottomTrailing) {
                VStack(spacing: 0) {
                    if showPreviewStage {
                        LiveBorderPreviewView(store: store)
                            .padding(.horizontal, 20)
                            .padding(.top, 14)
                            .padding(.bottom, 10)
                            .transition(.move(edge: .top).combined(with: .opacity))
                    }

                    ScrollView {
                        VStack(alignment: .leading, spacing: 18) {
                            if !searchQuery.trimmingCharacters(in: .whitespaces).isEmpty {
                                SearchFilteredPanelsView(query: searchQuery, store: store)
                            } else {
                                sectionHeader(selectedSection)
                                detailPanel(for: selectedSection)
                            }
                        }
                        .padding(.horizontal, 20)
                        .padding(.vertical, 14)
                    }
                }
                .background(Color(nsColor: .windowBackgroundColor))

                if let toast = store.toast {
                    ToastBannerView(toast: toast)
                        .padding(18)
                        .transition(.move(edge: .bottom).combined(with: .opacity))
                }
            }
            .toolbar {
                ToolbarItemGroup(placement: .automatic) {
                    Button {
                        withAnimation(.easeOut(duration: 0.2)) {
                            showPreviewStage.toggle()
                        }
                    } label: {
                        Label(showPreviewStage ? "Hide Preview" : "Show Preview", systemImage: showPreviewStage ? "eye.fill" : "eye.slash")
                    }
                    .help("Toggle Live Border Preview Stage")

                    Toggle(isOn: $store.liveApplyEnabled) {
                        Text("Live Apply")
                            .font(.system(size: 12))
                    }
                    .toggleStyle(.switch)
                    .controlSize(.small)
                    .help("Automatically push changes to the running borders daemon")

                    Button {
                        store.applyConfigurationNow(showConfirmation: true)
                    } label: {
                        Label("Apply", systemImage: "bolt.fill")
                    }
                    .help("Apply settings now (⌘R)")

                    Button {
                        store.saveToBordersrc()
                    } label: {
                        Label("Save", systemImage: "square.and.arrow.down")
                    }
                    .help("Save to ~/.config/borders/bordersrc (⌘S)")
                }
            }
        }
        // Hidden keyboard shortcut bindings for instant navigation & actions
        .background(
            Group {
                Button("") { isSearchFocused = true }.keyboardShortcut("f", modifiers: .command)
                Button("") { store.saveToBordersrc() }.keyboardShortcut("s", modifiers: .command)
                Button("") { store.applyConfigurationNow(showConfirmation: true) }.keyboardShortcut("r", modifiers: .command)
                Button("") { store.simulateFocusSwitch() }.keyboardShortcut("t", modifiers: .command)
                Button("") { store.copyCLICommand() }.keyboardShortcut("c", modifiers: [.command, .shift])
                Button("") { selectedSection = .appearance }.keyboardShortcut("1", modifiers: .command)
                Button("") { selectedSection = .geometry }.keyboardShortcut("2", modifiers: .command)
                Button("") { selectedSection = .engine }.keyboardShortcut("3", modifiers: .command)
                Button("") { selectedSection = .filters }.keyboardShortcut("4", modifiers: .command)
                Button("") { selectedSection = .overrides }.keyboardShortcut("5", modifiers: .command)
                Button("") { selectedSection = .presets }.keyboardShortcut("6", modifiers: .command)
                Button("") { selectedSection = .daemon }.keyboardShortcut("7", modifiers: .command)
            }
            .opacity(0)
            .frame(width: 0, height: 0)
        )
    }

    private var daemonDotColor: Color {
        switch store.daemonState {
        case .stopped, .unverified: return .secondary
        case .runningBundled: return .green
        case .runningExternal: return .orange
        }
    }

    @ViewBuilder
    private func sectionHeader(_ section: SidebarSection) -> some View {
        HStack(alignment: .firstTextBaseline) {
            Text(section.title)
                .font(.system(size: 21, weight: .bold))
            Spacer()
            KbdHint(keys: section.shortcutNumber)
        }
    }

    @ViewBuilder
    private func detailPanel(for section: SidebarSection) -> some View {
        switch section {
        case .appearance:
            AppearanceOptionsPanel(store: store)
        case .geometry:
            GeometryBehaviorPanel(store: store)
        case .engine:
            EnginePerformancePanel(store: store)
        case .filters:
            AppFiltersPanel(store: store)
        case .overrides:
            WindowOverridesPanel(store: store)
        case .presets:
            PresetsAndConfigPanel(store: store)
        case .daemon:
            DaemonAndLoginPanel(store: store)
        }
    }
}

private struct SidebarRow: View {
    let section: SidebarSection

    var body: some View {
        HStack {
            Label(section.title, systemImage: section.symbol)
                .font(.system(size: 13))
            Spacer()
            Text(section.shortcutNumber)
                .font(.system(size: 10, design: .monospaced))
                .foregroundStyle(.tertiary)
        }
    }
}

private struct SearchFilteredPanelsView: View {
    let query: String
    @ObservedObject var store: BordersAppStore

    var body: some View {
        let matches = SidebarSection.allCases.filter { $0.matches(query: query) }
        if matches.isEmpty {
            VStack(spacing: 10) {
                Image(systemName: "magnifyingglass")
                    .font(.system(size: 28))
                    .foregroundStyle(.secondary)
                Text("No options matching \"\(query)\"")
                    .font(.system(size: 14, weight: .medium))
                Text("Try searching for glow, gradient, fade, layer, hidpi, blacklist, or login.")
                    .font(.system(size: 12))
                    .foregroundStyle(.secondary)
            }
            .frame(maxWidth: .infinity)
            .padding(.vertical, 48)
        } else {
            ForEach(matches) { sec in
                VStack(alignment: .leading, spacing: 10) {
                    Label(sec.title, systemImage: sec.symbol)
                        .font(.system(size: 16, weight: .bold))
                    switch sec {
                    case .appearance: AppearanceOptionsPanel(store: store)
                    case .geometry: GeometryBehaviorPanel(store: store)
                    case .engine: EnginePerformancePanel(store: store)
                    case .filters: AppFiltersPanel(store: store)
                    case .overrides: WindowOverridesPanel(store: store)
                    case .presets: PresetsAndConfigPanel(store: store)
                    case .daemon: DaemonAndLoginPanel(store: store)
                    }
                }
            }
        }
    }
}

private struct ToastBannerView: View {
    let toast: ToastMessage

    var body: some View {
        HStack(spacing: 8) {
            Image(systemName: toast.icon)
                .foregroundStyle(toast.isError ? .red : .green)
            Text(toast.text)
                .font(.system(size: 12.5, weight: .medium))
        }
        .padding(.horizontal, 14)
        .padding(.vertical, 9)
        .background(.regularMaterial)
        .clipShape(Capsule())
        .shadow(color: .black.opacity(0.16), radius: 10, y: 4)
        .overlay(
            Capsule()
                .strokeBorder(Color.primary.opacity(0.1), lineWidth: 0.5)
        )
    }
}

// MARK: - About & License Views

private struct UpstreamPullRequestItem: Identifiable {
    let id: Int
    let title: String
    let url: URL

    static let all: [UpstreamPullRequestItem] = [
        UpstreamPullRequestItem(id: 191, title: "#191 fix: memory leak from unreleased CGContext on resize and orphaned borders", url: URL(string: "https://github.com/FelixKratz/JankyBorders/pull/191")!),
        UpstreamPullRequestItem(id: 195, title: "#195 Fix undefined behavior and unsafe fallback paths in events and drawings", url: URL(string: "https://github.com/FelixKratz/JankyBorders/pull/195")!),
        UpstreamPullRequestItem(id: 196, title: "#196 Add an active-only border mode", url: URL(string: "https://github.com/FelixKratz/JankyBorders/pull/196")!),
        UpstreamPullRequestItem(id: 203, title: "#203 [Feature] Add combined glow-gradient border style", url: URL(string: "https://github.com/FelixKratz/JankyBorders/pull/203")!),
        UpstreamPullRequestItem(id: 204, title: "#204 fix(border): debounce border redraws adaptively to prevent flicker without lag", url: URL(string: "https://github.com/FelixKratz/JankyBorders/pull/204")!),
        UpstreamPullRequestItem(id: 205, title: "#205 Harden IPC/event input handling against memory-safety bugs", url: URL(string: "https://github.com/FelixKratz/JankyBorders/pull/205")!),
        UpstreamPullRequestItem(id: 206, title: "#206 add a way to specify the colors of all borders", url: URL(string: "https://github.com/FelixKratz/JankyBorders/pull/206")!),
        UpstreamPullRequestItem(id: 208, title: "#208 perf: use CAContext nine-slice borders instead of a redrawn backing store", url: URL(string: "https://github.com/FelixKratz/JankyBorders/pull/208")!),
        UpstreamPullRequestItem(id: 210, title: "#210 fix mission control bug in macos 27", url: URL(string: "https://github.com/FelixKratz/JankyBorders/pull/210")!),
        UpstreamPullRequestItem(id: 211, title: "#211 add fade_duration option to fade border colors on focus change", url: URL(string: "https://github.com/FelixKratz/JankyBorders/pull/211")!),
        UpstreamPullRequestItem(id: 212, title: "#212 Fix order=above border flicker in Firefox", url: URL(string: "https://github.com/FelixKratz/JankyBorders/pull/212")!)
    ]
}

private enum LicenseTextLoader {
    static func loadLicenseText() -> String {
        if let url = Bundle.main.url(forResource: "LICENSE", withExtension: nil),
           let content = try? String(contentsOf: url, encoding: .utf8) {
            return content
        }
        return "GNU General Public License v3.0 — see LICENSE in the source repository."
    }
}

struct LicenseWindowView: View {
    var dismissAction: (() -> Void)? = nil
    private let licenseText = LicenseTextLoader.loadLicenseText()

    var body: some View {
        VStack(spacing: 0) {
            HStack {
                Text("GNU General Public License v3.0")
                    .font(.system(size: 14, weight: .semibold))
                Spacer()
                if let dismissAction {
                    Button("Done", action: dismissAction)
                        .buttonStyle(.borderedProminent)
                        .controlSize(.small)
                }
            }
            .padding(.horizontal, 16)
            .padding(.vertical, 12)

            Divider()

            ScrollView {
                Text(licenseText)
                    .font(.system(size: 11.5, design: .monospaced))
                    .textSelection(.enabled)
                    .frame(maxWidth: .infinity, alignment: .leading)
                    .padding(16)
            }
        }
        .frame(minWidth: 580, idealWidth: 640, minHeight: 420, idealHeight: 520)
    }
}

struct AboutStudioView: View {
    @State private var showLicenseSheet = false

    private var versionSummary: String {
        let shortVersion = (Bundle.main.object(forInfoDictionaryKey: "CFBundleShortVersionString") as? String) ?? "1.0"
        let buildNumber = (Bundle.main.object(forInfoDictionaryKey: "CFBundleVersion") as? String) ?? "1"
        return "Version \(shortVersion) (\(buildNumber))"
    }

    var body: some View {
        VStack(spacing: 16) {
            VStack(spacing: 6) {
                if let icon = NSImage(named: NSImage.applicationIconName) {
                    Image(nsImage: icon)
                        .resizable()
                        .frame(width: 72, height: 72)
                }

                Text("JankyBorders Studio")
                    .font(.system(size: 19, weight: .bold))

                Text(versionSummary)
                    .font(.system(size: 12))
                    .foregroundStyle(.secondary)

                HStack(spacing: 4) {
                    Text("Released under the")
                    Button("GPL 3.0 License") {
                        showLicenseSheet = true
                    }
                    .buttonStyle(.link)
                }
                .font(.system(size: 12))
                .padding(.top, 2)
            }

            VStack(alignment: .leading, spacing: 10) {
                Text("JankyBorders Studio is a front-end and fork of Felix Kratz's [JankyBorders](https://github.com/FelixKratz/JankyBorders). Alongside a UI, this build incorporates several upstream pull requests that remained unmerged at the time of creation:")
                    .font(.system(size: 12.5))
                    .fixedSize(horizontal: false, vertical: true)

                Divider()

                ScrollView {
                    VStack(alignment: .leading, spacing: 6) {
                        ForEach(UpstreamPullRequestItem.all) { pr in
                            Link(pr.title, destination: pr.url)
                                .font(.system(size: 12))
                                .lineLimit(1)
                                .frame(maxWidth: .infinity, alignment: .leading)
                        }
                    }
                    .padding(.vertical, 2)
                }
                .frame(height: 252)
            }
            .padding(14)
            .background(Color.primary.opacity(0.04))
            .clipShape(RoundedRectangle(cornerRadius: 10, style: .continuous))
            .overlay(
                RoundedRectangle(cornerRadius: 10, style: .continuous)
                    .strokeBorder(Color.primary.opacity(0.08), lineWidth: 0.5)
            )
        }
        .padding(22)
        .frame(width: 680)
        .background(Color(nsColor: .windowBackgroundColor))
        .sheet(isPresented: $showLicenseSheet) {
            LicenseWindowView {
                showLicenseSheet = false
            }
        }
    }
}

@MainActor
final class HelpWindowController {
    static let shared = HelpWindowController()

    private var aboutWindow: NSWindow?
    private var licenseWindow: NSWindow?

    private init() {}

    static func makeAboutWindow() -> NSWindow {
        let hostingController = NSHostingController(rootView: AboutStudioView())
        let window = NSWindow(contentViewController: hostingController)
        window.title = "About JankyBorders Studio"
        window.styleMask = [.titled, .closable]
        window.isExcludedFromWindowsMenu = true
        window.isReleasedWhenClosed = false
        window.setContentSize(hostingController.view.fittingSize)
        return window
    }

    static func makeLicenseWindow() -> NSWindow {
        let hostingController = NSHostingController(rootView: LicenseWindowView())
        let window = NSWindow(contentViewController: hostingController)
        window.title = "GPL 3.0 License"
        window.styleMask = [.titled, .closable, .resizable, .miniaturizable]
        window.isExcludedFromWindowsMenu = true
        window.isReleasedWhenClosed = false
        window.setContentSize(NSSize(width: 640, height: 520))
        return window
    }

    func showAboutWindow() {
        NSApp.setActivationPolicy(.regular)
        let isNew = (aboutWindow == nil)
        let window = aboutWindow ?? Self.makeAboutWindow()
        aboutWindow = window
        if isNew {
            window.center()
        }
        window.makeKeyAndOrderFront(nil)
        NSApp.activate(ignoringOtherApps: true)
    }

    func showLicenseWindow() {
        NSApp.setActivationPolicy(.regular)
        let isNew = (licenseWindow == nil)
        let window = licenseWindow ?? Self.makeLicenseWindow()
        licenseWindow = window
        if isNew {
            window.center()
        }
        window.makeKeyAndOrderFront(nil)
        NSApp.activate(ignoringOtherApps: true)
    }
}

// MARK: - App Entry Point & AppKit Lifecycle

final class JankyBordersAppDelegate: NSObject, NSApplicationDelegate {
    func applicationDidFinishLaunching(_ notification: Notification) {
        NSColorPanel.shared.showsAlpha = true
        NSColorPanel.shared.isContinuous = true
        NSApp.setActivationPolicy(.regular)
        NSApp.activate(ignoringOtherApps: true)
    }

    func applicationShouldTerminateAfterLastWindowClosed(_ sender: NSApplication) -> Bool {
        // The background borders daemon runs independently of the Studio UI process
        return true
    }

    func applicationWillTerminate(_ notification: Notification) {
        // A directly launched daemon can outlive Studio in its process
        // coalition. Do not leave the exited UI registered as a foreground app.
        NSApp.setActivationPolicy(.accessory)
    }
}

@main
struct JankyBordersStudioApp: App {
    @NSApplicationDelegateAdaptor(JankyBordersAppDelegate.self) private var appDelegate
    @StateObject private var store = BordersAppStore()

    var body: some Scene {
        Window("JankyBorders Studio", id: "studio-main") {
            ContentView(store: store)
                .frame(minWidth: 820, idealWidth: 960, minHeight: 620, idealHeight: 740)
        }
        .defaultSize(width: 960, height: 740)
        .commands {
            CommandGroup(replacing: .appInfo) {
                Button("About JankyBorders Studio") {
                    HelpWindowController.shared.showAboutWindow()
                }
            }
            CommandGroup(replacing: .newItem) {}
            CommandGroup(replacing: .help) {
                Button("GPL 3.0 License") {
                    HelpWindowController.shared.showLicenseWindow()
                }
            }
        }
    }
}
