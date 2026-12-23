// SPDX-License-Identifier: GPL-3.0-only
//
// Copyright (C) 2026 RHPT.
//
// This file is part of JankyBorders Studio, a front-end and fork of
// JankyBorders, and is licensed under the GNU General Public License v3.0.
// This program comes with ABSOLUTELY NO WARRANTY; see LICENSE for details.

import AppKit
import ServiceManagement
import SwiftUI
import UniformTypeIdentifiers

// MARK: - Reusable Native Card Primitives

struct SettingsCard<Content: View>: View {
    let title: String
    let subtitle: String?
    @ViewBuilder var content: Content

    init(_ title: String, subtitle: String? = nil, @ViewBuilder content: () -> Content) {
        self.title = title
        self.subtitle = subtitle
        self.content = content()
    }

    var body: some View {
        VStack(alignment: .leading, spacing: 14) {
            VStack(alignment: .leading, spacing: 2) {
                Text(title)
                    .font(.system(size: 15, weight: .semibold))
                if let subtitle {
                    Text(subtitle)
                        .font(.system(size: 12))
                        .foregroundStyle(.secondary)
                }
            }
            content
        }
        .padding(16)
        .frame(maxWidth: .infinity, alignment: .leading)
        .background(
            RoundedRectangle(cornerRadius: 10, style: .continuous)
                .fill(Color(nsColor: .controlBackgroundColor))
        )
        .overlay(
            RoundedRectangle(cornerRadius: 10, style: .continuous)
                .strokeBorder(Color.primary.opacity(0.08), lineWidth: 0.5)
        )
    }
}

struct KbdHint: View {
    let keys: String

    var body: some View {
        Text(keys)
            .font(.system(size: 11, weight: .medium, design: .monospaced))
            .foregroundStyle(.secondary)
            .padding(.horizontal, 6)
            .padding(.vertical, 2)
            .background(Color.primary.opacity(0.07))
            .clipShape(RoundedRectangle(cornerRadius: 4, style: .continuous))
            .overlay(
                RoundedRectangle(cornerRadius: 4, style: .continuous)
                    .strokeBorder(Color.primary.opacity(0.12), lineWidth: 0.5)
            )
    }
}

// MARK: - 1. Appearance & Colors Panel

struct AppearanceOptionsPanel: View {
    @ObservedObject var store: BordersAppStore

    var body: some View {
        VStack(alignment: .leading, spacing: 16) {
            ColorStyleCardEditor(
                title: "Active Window Border",
                subtitle: "Applied to the currently focused window (supports Solid, 2-Side, 4-Side, Gradient & Glow).",
                cliFlagName: "active_color",
                allowGradient: true,
                styleConfig: $store.config.activeColor
            )

            SettingsCard(
                "Inactive Window Borders",
                subtitle: "Draw borders on unfocused windows (also used as the endpoint for focus fade transitions)."
            ) {
                Toggle("Enable Inactive Window Borders", isOn: $store.config.inactiveBordersEnabled)
                    .font(.system(size: 13, weight: .medium))

                Text("Turn this off to hide outlines on inactive windows (`inactive_color=0x00000000`) while keeping your color settings saved and allowing CoreAnimation layer rendering.")
                    .font(.system(size: 11.5))
                    .foregroundStyle(.secondary)

                if store.config.inactiveBordersEnabled {
                    if store.config.activeOnly {
                        HStack(spacing: 8) {
                            Image(systemName: "info.circle.fill")
                                .foregroundStyle(.orange)
                            Text("Active Window Only mode is currently enabled — inactive borders are not drawn until Active Only is turned off.")
                                .font(.system(size: 12))
                                .foregroundStyle(.secondary)
                            Spacer()
                            Button("Disable Active Only") {
                                store.config.activeOnly = false
                            }
                            .buttonStyle(.bordered)
                            .controlSize(.small)
                        }
                        .padding(10)
                        .background(Color.orange.opacity(0.08))
                        .clipShape(RoundedRectangle(cornerRadius: 8, style: .continuous))
                    }

                    ColorStyleCardEditor(
                        title: "Inactive Border Style",
                        subtitle: "Applied to unfocused windows.",
                        cliFlagName: "inactive_color",
                        allowGradient: true,
                        styleConfig: $store.config.inactiveColor
                    )
                    .opacity(store.config.activeOnly ? 0.65 : 1.0)
                } else {
                    HStack(spacing: 8) {
                        Image(systemName: "terminal")
                            .font(.system(size: 11))
                            .foregroundStyle(.secondary)
                        Text("inactive_color=0x00000000")
                            .font(.system(size: 11, design: .monospaced))
                            .foregroundStyle(.secondary)
                        Spacer()
                        Text("Disabled")
                            .font(.system(size: 11, weight: .medium))
                            .foregroundStyle(.secondary)
                    }
                    .padding(.horizontal, 10)
                    .padding(.vertical, 6)
                    .background(Color.primary.opacity(0.04))
                    .clipShape(RoundedRectangle(cornerRadius: 6, style: .continuous))
                }
            }

            SettingsCard(
                "Window Background Fill",
                subtitle: "Draws a translucent fill behind target windows (only supported with solid/per-side colors when Order is Below)."
            ) {
                Toggle("Enable Background Fill (background_color)", isOn: $store.config.backgroundEnabled)
                    .font(.system(size: 13, weight: .medium))

                if store.config.backgroundEnabled {
                    if store.config.position == .inside {
                        Text("Inside borders hide the background fill. Your tint is saved for other placements.")
                            .font(.system(size: 12))
                            .foregroundStyle(.secondary)
                    } else if store.config.order == .above {
                        HStack(spacing: 8) {
                            Image(systemName: "exclamationmark.triangle.fill")
                                .foregroundStyle(.orange)
                            Text("Background fill is hidden while Border Order is set to Above Window.")
                                .font(.system(size: 12))
                                .foregroundStyle(.secondary)
                            Spacer()
                            Button("Switch to Below") {
                                store.config.order = .below
                            }
                            .buttonStyle(.bordered)
                            .controlSize(.small)
                        }
                        .padding(8)
                        .background(Color.orange.opacity(0.08))
                        .clipShape(RoundedRectangle(cornerRadius: 6, style: .continuous))
                    }

                    Divider()

                    ARGBColorRowEditor(label: "Background Tint", color: $store.config.backgroundColor.solidColor)
                }
            }
        }
    }
}

private struct GapControls: View {
    @Binding var gap: Double

    var body: some View {
        Slider(value: $gap, in: 0...24, step: 0.5)
            .accessibilityLabel("Border Gap")
        Stepper(value: $gap, in: 0...64, step: 0.5) {
            Text("\(gap.formatted(.number.precision(.fractionLength(1...3)))) pt")
                .font(.system(size: 12, design: .monospaced))
                .frame(minWidth: 56, alignment: .trailing)
        }
        .accessibilityLabel("Border Gap")
        .accessibilityValue("\(gap.formatted()) points")
    }
}

// MARK: - 2. Geometry & Behavior Panel

struct GeometryBehaviorPanel: View {
    @ObservedObject var store: BordersAppStore

    var body: some View {
        VStack(alignment: .leading, spacing: 16) {
            SettingsCard("Border Visibility", subtitle: "Pausing hides all borders, including window overrides. The daemon keeps running.") {
                Toggle("Pause Borders", isOn: $store.config.paused)
            }

            SettingsCard("Corner Style (style)", subtitle: "Controls how border corners conform to macOS window frames.") {
                HStack(spacing: 12) {
                    ForEach(BorderStyleOption.allCases) { option in
                        let isSelected = store.config.style == option
                        Button {
                            withAnimation(.easeOut(duration: 0.15)) {
                                store.config.style = option
                            }
                        } label: {
                            VStack(alignment: .leading, spacing: 6) {
                                HStack {
                                    Image(systemName: option.symbolName)
                                        .font(.system(size: 16, weight: .semibold))
                                        .foregroundStyle(isSelected ? Color.accentColor : .secondary)
                                    Spacer()
                                    if isSelected {
                                        Image(systemName: "checkmark.circle.fill")
                                            .foregroundStyle(Color.accentColor)
                                    }
                                }
                                Text(option.title)
                                    .font(.system(size: 13, weight: .semibold))
                                    .foregroundStyle(.primary)
                                Text(option.subtitle)
                                    .font(.system(size: 11))
                                    .foregroundStyle(.secondary)
                                    .fixedSize(horizontal: false, vertical: true)
                            }
                            .padding(12)
                            .frame(maxWidth: .infinity, minHeight: 94, alignment: .topLeading)
                            .background(
                                RoundedRectangle(cornerRadius: 8, style: .continuous)
                                    .fill(isSelected ? Color.accentColor.opacity(0.1) : Color.primary.opacity(0.03))
                            )
                            .overlay(
                                RoundedRectangle(cornerRadius: 8, style: .continuous)
                                    .strokeBorder(isSelected ? Color.accentColor : Color.primary.opacity(0.08), lineWidth: isSelected ? 1.5 : 0.5)
                            )
                        }
                        .buttonStyle(.plain)
                    }
                }
            }

            SettingsCard("Border Width, Gap & Resolution", subtitle: "The gap adds transparent space between the window and the border.") {
                VStack(alignment: .leading, spacing: 12) {
                    HStack(spacing: 12) {
                        Text("Border Width")
                            .font(.system(size: 13, weight: .medium))
                            .frame(width: 120, alignment: .leading)

                        Slider(value: $store.config.width, in: 1.0...24.0, step: 0.5)

                        Stepper(value: $store.config.width, in: 0.5...64.0, step: 0.5) {
                            Text(String(format: "%.1f pt", store.config.width))
                                .font(.system(size: 12, design: .monospaced))
                                .frame(width: 56, alignment: .trailing)
                        }
                    }

                    HStack(spacing: 6) {
                        Text("Quick Widths:")
                            .font(.system(size: 11))
                            .foregroundStyle(.secondary)
                        ForEach([2.0, 4.0, 5.0, 6.0, 8.0, 12.0], id: \.self) { presetWidth in
                            Button(String(format: "%.0fpt", presetWidth)) {
                                store.config.width = presetWidth
                            }
                            .buttonStyle(.bordered)
                            .controlSize(.mini)
                        }
                    }
                    .padding(.leading, 132)

                    HStack(spacing: 12) {
                        Text("Border Gap")
                            .font(.system(size: 13, weight: .medium))
                            .frame(width: 120, alignment: .leading)
                        GapControls(gap: $store.config.gap)
                    }

                    Divider()

                    Toggle(isOn: $store.config.hidpi) {
                        VStack(alignment: .leading, spacing: 2) {
                            Text("Retina HiDPI Rendering (hidpi=on)")
                                .font(.system(size: 13, weight: .medium))
                            Text("Draws borders at 2x backing resolution for crisp rounded corners and glows on Retina displays.")
                                .font(.system(size: 11))
                                .foregroundStyle(.secondary)
                        }
                    }
                }
            }

            SettingsCard("Border Placement") {
                Picker("Border Placement", selection: $store.config.position) {
                    ForEach(BorderPositionOption.allCases) { option in
                        Text(option.title).tag(option)
                    }
                }
                .pickerStyle(.segmented)
                .labelsHidden()

                Text(store.config.position.subtitle)
                    .font(.system(size: 12))
                    .foregroundStyle(.secondary)
                    .fixedSize(horizontal: false, vertical: true)

                Divider()

                let inside = store.config.position == .inside
                Picker("Window Z-Order", selection: inside ? .constant(.above) : $store.config.order) {
                    ForEach(BorderOrderOption.allCases) { opt in
                        Text(opt.title).tag(opt)
                    }
                }
                .pickerStyle(.segmented)
                .disabled(inside)

                Text(inside
                     ? "Inside borders must draw above the window. Your previous order is saved."
                     : store.config.order.subtitle)
                    .font(.system(size: 12))
                    .foregroundStyle(.secondary)
                    .fixedSize(horizontal: false, vertical: true)
            }

            SettingsCard("Focus Transition Fade (fade_duration)", subtitle: "Smoothstep 120Hz color & glow interpolation when moving focus between windows.") {
                HStack(spacing: 12) {
                    Text("Duration")
                        .font(.system(size: 13, weight: .medium))
                        .frame(width: 120, alignment: .leading)

                    Slider(value: $store.config.fadeDuration, in: 0...600, step: 10)

                    Text(store.config.fadeDuration == 0 ? "Off (0 ms)" : "\(Int(store.config.fadeDuration)) ms")
                        .font(.system(size: 12, design: .monospaced))
                        .frame(width: 84, alignment: .trailing)
                }

                HStack(spacing: 6) {
                    Text("Presets:")
                        .font(.system(size: 11))
                        .foregroundStyle(.secondary)
                    ForEach([0.0, 100.0, 160.0, 220.0, 350.0], id: \.self) { ms in
                        Button(ms == 0 ? "Instant (0ms)" : "\(Int(ms))ms") {
                            store.config.fadeDuration = ms
                        }
                        .buttonStyle(.bordered)
                        .controlSize(.mini)
                    }
                    Spacer()
                    Button("Preview Fade (⌘T)") {
                        store.simulateFocusSwitch()
                    }
                    .buttonStyle(.bordered)
                    .controlSize(.small)
                }
                .padding(.leading, 132)
            }
        }
    }
}

// MARK: - 3. Engine & Performance Panel

struct EnginePerformancePanel: View {
    @ObservedObject var store: BordersAppStore

    var body: some View {
        VStack(alignment: .leading, spacing: 16) {
            SettingsCard("Rendering Backend (renderer)", subtitle: "Select how border windows are composited in macOS WindowServer.") {
                VStack(alignment: .leading, spacing: 10) {
                    Picker("Renderer", selection: $store.config.renderer) {
                        ForEach(RendererOption.allCases) { r in
                            Text(r.title).tag(r)
                        }
                    }
                    .pickerStyle(.segmented)
                    .labelsHidden()

                    Text(store.config.renderer.subtitle)
                        .font(.system(size: 12))
                        .foregroundStyle(.secondary)

                    if store.config.renderer == .layer {
                        let effective = store.config.layerRendererEffective
                        HStack(alignment: .top, spacing: 8) {
                            Image(systemName: effective ? "checkmark.circle.fill" : "exclamationmark.triangle.fill")
                                .foregroundStyle(effective ? Color.green : Color.orange)
                            VStack(alignment: .leading, spacing: 4) {
                                if effective {
                                    Text(store.config.position == .automatic
                                         ? "Windows with inset edges use CoreGraphics. Other windows use layer rendering."
                                         : "Layer rendering is active. Inactive borders are invisible, so stacking is unaffected.")
                                    if !store.config.activeOnly && store.config.fadeDuration > 0 {
                                        Text("With a focus fade, the border of the window losing focus can briefly appear over the newly focused window.")
                                            .foregroundStyle(.secondary)
                                    }
                                } else if store.config.position == .inside {
                                    Text("Inside borders use CoreGraphics. Your layer preference is saved for other placements.")
                                } else {
                                    Text("Using CoreGraphics instead. Your inactive borders (or background fill) are visible, and layer border windows would be drawn over the focused window. Disable Inactive Window Borders or turn on Active Window Only to use layer rendering.")
                                }
                            }
                            .font(.system(size: 12))
                            Spacer(minLength: 8)
                            if !effective && store.config.position != .inside {
                                VStack(alignment: .trailing, spacing: 6) {
                                    Button("Disable Inactive Borders") {
                                        store.config.inactiveBordersEnabled = false
                                    }
                                    .buttonStyle(.bordered)
                                    .controlSize(.small)

                                    Button("Use CoreGraphics") {
                                        store.config.renderer = .cg
                                    }
                                    .buttonStyle(.bordered)
                                    .controlSize(.small)
                                }
                            }
                        }
                        .padding(10)
                        .background((effective ? Color.green : Color.orange).opacity(0.08))
                        .clipShape(RoundedRectangle(cornerRadius: 8, style: .continuous))
                    }
                }
            }

            SettingsCard("Memory & Lifecycle Optimizations", subtitle: "Fine-tune WindowServer surface usage and focus tracking.") {
                VStack(alignment: .leading, spacing: 14) {
                    Toggle(isOn: $store.config.activeOnly) {
                        VStack(alignment: .leading, spacing: 2) {
                            Text("Active Window Only (active_only=on)")
                                .font(.system(size: 13, weight: .medium))
                            Text("Keeps only one border instance alive, detaching and reusing it as focus moves across windows and spaces.")
                                .font(.system(size: 11))
                                .foregroundStyle(.secondary)
                        }
                    }

                    Divider()

                    HStack(alignment: .top, spacing: 12) {
                        Toggle(isOn: $store.config.axFocus) {
                            VStack(alignment: .leading, spacing: 2) {
                                Text("Accessibility Focus Resolution (ax_focus=on)")
                                    .font(.system(size: 13, weight: .medium))
                                Text(axFocusSubtitle)
                                    .font(.system(size: 11))
                                    .foregroundStyle(.secondary)
                            }
                        }

                        Spacer()

                        HStack(spacing: 6) {
                            Circle()
                                .fill(store.engineUsesAX ? Color.green : Color.secondary)
                                .frame(width: 8, height: 8)
                            Text(store.axTrusted == nil ? "Helper status unavailable" : (store.engineUsesAX ? "Accessibility focus" : "WindowServer focus"))
                                .font(.system(size: 11, weight: .medium))
                                .foregroundStyle(.secondary)

                            if store.config.axFocus && store.axTrusted == false {
                                Button("Grant Access…") {
                                    store.requestAccessibilityPermission()
                                }
                                .buttonStyle(.bordered)
                                .controlSize(.small)
                            }
                        }
                    }

                    if store.config.axFocus && store.axTrusted == false {
                        HStack(alignment: .top, spacing: 8) {
                            Image(systemName: "hand.raised.fill")
                                .font(.system(size: 12))
                                .foregroundStyle(.orange)
                                .padding(.top, 1)

                            Text(
                                usesSystemProtectionOverridePane
                                ? "Falling back to WindowServer focus until authorized. On macOS 27+, clicking Grant Access… opens Privacy & Security > System & App Protection Override (the Accessibility list is reserved for apps with Apple’s assistive-technology entitlement)."
                                : "Falling back to WindowServer focus until borders is authorized in Privacy & Security > Accessibility."
                            )
                            .font(.system(size: 11))
                            .foregroundStyle(.secondary)
                            .fixedSize(horizontal: false, vertical: true)
                        }
                        .padding(10)
                        .frame(maxWidth: .infinity, alignment: .leading)
                        .background(Color.orange.opacity(0.08))
                        .clipShape(RoundedRectangle(cornerRadius: 8, style: .continuous))
                    }
                }
            }

        }
    }

    private var usesSystemProtectionOverridePane: Bool {
        ProcessInfo.processInfo.operatingSystemVersion.majorVersion >= 27
    }

    private var axFocusSubtitle: String {
        if usesSystemProtectionOverridePane {
            return "Uses the macOS Accessibility API to resolve the focused window (recommended for tiling window managers such as yabai). On macOS 27+, non-assistive tools are authorized under Privacy & Security > System & App Protection Override. Leave off to track focus via WindowServer with no extra permissions."
        }
        return "Uses the macOS Accessibility API to resolve the focused window (recommended for tiling window managers such as yabai). Requires authorization in Privacy & Security > Accessibility. Leave off to track focus via WindowServer with no extra permissions."
    }
}

// MARK: - 4. App Filters Panel (Blacklist & Whitelist + Drag & Drop)

struct AppFiltersPanel: View {
    @ObservedObject var store: BordersAppStore

    var body: some View {
        VStack(alignment: .leading, spacing: 16) {
            AppFilterListCard(
                title: "Blacklist — Excluded Applications",
                subtitle: "Windows belonging to these process names will never receive borders. Drag .app bundles here from Finder, click to browse, or pick a running app.",
                cliPrefix: "blacklist",
                apps: $store.config.blacklist,
                isBlacklist: true,
                store: store
            )

            AppFilterListCard(
                title: "Whitelist — Exclusive Applications",
                subtitle: "When non-empty, ONLY applications in this list receive borders (all other apps are ignored).",
                cliPrefix: "whitelist",
                apps: $store.config.whitelist,
                isBlacklist: false,
                store: store
            )
        }
    }
}

private struct AppFilterListCard: View {
    let title: String
    let subtitle: String
    let cliPrefix: String
    @Binding var apps: [String]
    let isBlacklist: Bool
    @ObservedObject var store: BordersAppStore

    @State private var draftAppName = ""
    @State private var isDropTargeted = false
    @State private var showRunningAppsPopover = false

    var body: some View {
        SettingsCard(title, subtitle: subtitle) {
            // Input & Running App Picker Bar
            HStack(spacing: 8) {
                TextField("Enter process name (e.g. Finder, Safari, kitty)…", text: $draftAppName)
                    .textFieldStyle(.roundedBorder)
                    .onSubmit {
                        addDraft()
                    }

                Button("Add") {
                    addDraft()
                }
                .buttonStyle(.borderedProminent)
                .disabled(draftAppName.trimmingCharacters(in: .whitespaces).isEmpty)

                Button {
                    showRunningAppsPopover.toggle()
                } label: {
                    Label("Running Apps…", systemImage: "app.badge.checkmark")
                }
                .buttonStyle(.bordered)
                .popover(isPresented: $showRunningAppsPopover, arrowEdge: .bottom) {
                    RunningAppsPickerPopover { selectedName in
                        store.addFilterApp(selectedName, toBlacklist: isBlacklist)
                    }
                }

                if !apps.isEmpty {
                    Button("Clear All") {
                        apps.removeAll()
                    }
                    .buttonStyle(.borderless)
                    .foregroundStyle(.red)
                }
            }

            // Drop Zone + Chips
            VStack(alignment: .leading, spacing: 10) {
                if apps.isEmpty {
                    VStack(spacing: 6) {
                        Image(systemName: "arrow.down.app.dashed")
                            .font(.system(size: 22))
                            .foregroundStyle(isDropTargeted ? Color.accentColor : .secondary)
                        Text("Drop an app here or click to browse…")
                            .font(.system(size: 12))
                            .foregroundStyle(.secondary)
                    }
                    .frame(maxWidth: .infinity)
                    .padding(.vertical, 20)
                } else {
                    FlowTagsLayout(items: apps) { app in
                        HStack(spacing: 5) {
                            Image(systemName: "app.fill")
                                .font(.system(size: 10))
                                .foregroundStyle(.secondary)
                            Text(app)
                                .font(.system(size: 12, weight: .medium))
                            Button {
                                store.removeFilterApp(app, fromBlacklist: isBlacklist)
                            } label: {
                                Image(systemName: "xmark")
                                    .font(.system(size: 9, weight: .bold))
                                    .foregroundStyle(.secondary)
                            }
                            .buttonStyle(.plain)
                        }
                        .padding(.horizontal, 9)
                        .padding(.vertical, 5)
                        .background(Color.primary.opacity(0.07))
                        .clipShape(RoundedRectangle(cornerRadius: 6, style: .continuous))
                    }
                }
            }
            .padding(12)
            .frame(maxWidth: .infinity, alignment: .leading)
            .background(
                RoundedRectangle(cornerRadius: 8, style: .continuous)
                    .fill(isDropTargeted ? Color.accentColor.opacity(0.08) : Color.primary.opacity(0.025))
            )
            .overlay(
                RoundedRectangle(cornerRadius: 8, style: .continuous)
                    .strokeBorder(
                        isDropTargeted ? Color.accentColor : Color.primary.opacity(0.1),
                        style: StrokeStyle(lineWidth: isDropTargeted ? 1.5 : 0.5, dash: apps.isEmpty || isDropTargeted ? [5, 4] : [])
                    )
            )
            .contentShape(Rectangle())
            .onTapGesture { browseApps() }
            .accessibilityAction(named: "Browse Applications") { browseApps() }
            .onDrop(of: [.fileURL], isTargeted: $isDropTargeted) { providers in
                handleDroppedApps(providers)
            }
        }
    }

    private func browseApps() {
        let panel = NSOpenPanel()
        panel.allowedContentTypes = [.applicationBundle]
        panel.directoryURL = URL(fileURLWithPath: "/Applications")
        panel.allowsMultipleSelection = true
        panel.prompt = "Add"
        guard panel.runModal() == .OK else { return }
        for url in panel.urls { addBundle(url) }
    }

    private func addBundle(_ url: URL) {
        if let name = BordersAppStore.appFilterName(url) {
            store.addFilterApp(name, toBlacklist: isBlacklist)
        }
    }

    private func addDraft() {
        let trimmed = draftAppName.trimmingCharacters(in: .whitespacesAndNewlines)
        guard !trimmed.isEmpty else { return }
        store.addFilterApp(trimmed, toBlacklist: isBlacklist)
        draftAppName = ""
    }

    private func handleDroppedApps(_ providers: [NSItemProvider]) -> Bool {
        var accepted = false
        for provider in providers where provider.canLoadObject(ofClass: URL.self) {
            accepted = true
            _ = provider.loadObject(ofClass: URL.self) { url, _ in
                guard let url else { return }
                Task { @MainActor in
                    addBundle(url)
                }
            }
        }
        return accepted
    }
}

private struct RunningAppsPickerPopover: View {
    let onSelect: (String) -> Void

    private var runningApps: [(name: String, key: String, icon: NSImage?)] {
        let apps = NSWorkspace.shared.runningApplications
            .filter { $0.activationPolicy == .regular }
            .compactMap { app -> (String, String, NSImage?)? in
                let procName = app.bundleURL.flatMap(BordersAppStore.appFilterName) ?? app.executableURL?.lastPathComponent
                guard let name = procName, !name.isEmpty else { return nil }
                return (app.localizedName ?? name, name, app.icon)
            }
        var seen = Set<String>()
        return apps.filter { seen.insert($0.1).inserted }.sorted { $0.0.localizedCaseInsensitiveCompare($1.0) == .orderedAscending }
    }

    var body: some View {
        VStack(alignment: .leading, spacing: 8) {
            Text("Running Applications")
                .font(.system(size: 12, weight: .semibold))
                .foregroundStyle(.secondary)
                .padding(.horizontal, 8)
                .padding(.top, 6)

            ScrollView {
                VStack(alignment: .leading, spacing: 2) {
                    ForEach(runningApps, id: \.key) { item in
                        Button {
                            onSelect(item.key)
                        } label: {
                            HStack(spacing: 8) {
                                if let icon = item.icon {
                                    Image(nsImage: icon)
                                        .resizable()
                                        .frame(width: 18, height: 18)
                                }
                                Text(item.name)
                                    .font(.system(size: 12))
                                Spacer()
                                Image(systemName: "plus.circle")
                                    .font(.system(size: 11))
                                    .foregroundStyle(.secondary)
                            }
                            .padding(.horizontal, 8)
                            .padding(.vertical, 5)
                            .contentShape(Rectangle())
                        }
                        .buttonStyle(.plain)
                    }
                }
            }
            .frame(width: 240, height: 240)
        }
        .padding(6)
    }
}

private struct FlowTagsLayout<Item: Hashable, ItemView: View>: View {
    let items: [Item]
    @ViewBuilder let itemView: (Item) -> ItemView

    var body: some View {
        LazyVGrid(columns: [GridItem(.adaptive(minimum: 120), spacing: 8)], alignment: .leading, spacing: 8) {
            ForEach(items, id: \.self) { item in
                itemView(item)
            }
        }
    }
}

// MARK: - 5. Per-Window Overrides Panel (apply-to=<wid>)

struct WindowOverridesPanel: View {
    @ObservedObject var store: BordersAppStore

    @State private var selectedWID: UInt32 = 0
    @State private var manualWIDText: String = ""
    @State private var overrideActiveEnabled = true
    @State private var overrideActiveColor = ColorStyleConfig(mode: .solid, glow: true, solidColor: ARGBColor(argb: 0xFFFF6B6B))
    @State private var overrideInactiveEnabled = false
    @State private var overrideInactiveShown = true
    @State private var overrideInactiveColor = ColorStyleConfig(mode: .solid, glow: false, solidColor: ARGBColor(argb: 0x5545475A))
    @State private var overrideWidthEnabled = false
    @State private var overrideWidth: Double = 6.0
    @State private var overrideGapEnabled = false
    @State private var overrideGap: Double = 0.0
    @State private var overrideStyleEnabled = false
    @State private var overrideStyle: BorderStyleOption = .round
    @State private var overrideOrderEnabled = false
    @State private var overrideOrder: BorderOrderOption = .above

    var body: some View {
        VStack(alignment: .leading, spacing: 16) {
            SettingsCard(
                "Target Window Override (apply-to=<wid>)",
                subtitle: "Assign custom border styling to a specific live macOS window ID without changing global defaults."
            ) {
                HStack(spacing: 10) {
                    Picker("Select Open Window", selection: $selectedWID) {
                        Text("Choose an on-screen window…").tag(UInt32(0))
                        ForEach(store.openWindows) { win in
                            Text(win.displayLabel).tag(win.wid)
                        }
                    }
                    .onChange(of: selectedWID) { _, newVal in
                        if newVal > 0 {
                            manualWIDText = "\(newVal)"
                        }
                    }

                    Button {
                        store.refreshOpenWindows()
                    } label: {
                        Label("Refresh", systemImage: "arrow.clockwise")
                    }
                    .buttonStyle(.bordered)

                    TextField("WID", text: $manualWIDText)
                        .font(.system(size: 12, design: .monospaced))
                        .textFieldStyle(.roundedBorder)
                        .frame(width: 84)
                }

                Divider()

                Toggle("Custom Active Border", isOn: $overrideActiveEnabled)
                if overrideActiveEnabled {
                    ColorStyleCardEditor(
                        title: "Override Active Border",
                        subtitle: "Custom active color/glow for the selected window.",
                        cliFlagName: "active_color",
                        allowGradient: true,
                        styleConfig: $overrideActiveColor
                    )
                }

                VStack(alignment: .leading, spacing: 10) {
                    Toggle("Custom Inactive Border", isOn: $overrideInactiveEnabled)
                    if overrideInactiveEnabled {
                        Toggle("Show Inactive Border", isOn: $overrideInactiveShown)
                            .padding(.leading, 12)
                        if overrideInactiveShown {
                            ColorStyleCardEditor(
                                title: "Override Inactive Border",
                                subtitle: "Custom inactive color/glow for the selected window.",
                                cliFlagName: "inactive_color",
                                allowGradient: true,
                                styleConfig: $overrideInactiveColor
                            )
                        }
                    }
                }

                HStack(spacing: 16) {
                    Toggle("Custom Width", isOn: $overrideWidthEnabled)
                    if overrideWidthEnabled {
                        Slider(value: $overrideWidth, in: 1...24, step: 0.5)
                        Text(String(format: "%.1fpt", overrideWidth))
                            .font(.system(size: 12, design: .monospaced))
                    }
                }

                HStack(spacing: 16) {
                    Toggle("Custom Gap", isOn: $overrideGapEnabled)
                    if overrideGapEnabled {
                        GapControls(gap: $overrideGap)
                    }
                }

                HStack(spacing: 16) {
                    Toggle("Custom Corner Style", isOn: $overrideStyleEnabled)
                    if overrideStyleEnabled {
                        Picker("", selection: $overrideStyle) {
                            ForEach(BorderStyleOption.allCases) { s in
                                Text(s.title).tag(s)
                            }
                        }
                        .pickerStyle(.segmented)
                        .frame(width: 220)
                    }
                }

                HStack(spacing: 16) {
                    Toggle("Custom Z-Order", isOn: $overrideOrderEnabled)
                    if overrideOrderEnabled {
                        Picker("", selection: $overrideOrder) {
                            ForEach(BorderOrderOption.allCases) { o in
                                Text(o.title).tag(o)
                            }
                        }
                        .pickerStyle(.segmented)
                        .frame(width: 220)
                    }
                }
                .disabled(store.config.position == .inside)
                .help("Inside borders always draw above the window.")

                HStack {
                    Spacer()
                    Button {
                        guard let wid = UInt32(manualWIDText.trimmingCharacters(in: .whitespaces)), wid > 0 else {
                            store.showToast(icon: "exclamationmark.circle", text: "Select a window or enter a valid Window ID", isError: true)
                            return
                        }
                        let matched = store.openWindows.first { $0.wid == wid }
                        let ov = WindowOverrideConfig(
                            wid: wid,
                            appName: matched?.appName ?? "Window",
                            windowTitle: matched?.windowTitle ?? "",
                            overrideActiveColor: overrideActiveEnabled,
                            activeColor: overrideActiveColor,
                            overrideInactiveColor: overrideInactiveEnabled,
                            inactiveBordersEnabled: overrideInactiveShown,
                            inactiveColor: overrideInactiveColor,
                            overrideWidth: overrideWidthEnabled,
                            width: overrideWidth,
                            gap: overrideGapEnabled ? overrideGap : nil,
                            overrideStyle: overrideStyleEnabled,
                            style: overrideStyle,
                            overrideOrder: overrideOrderEnabled,
                            order: overrideOrder
                        )
                        store.applyWindowOverride(ov)
                    } label: {
                        Label("Apply Window Override", systemImage: "macwindow.badge.plus")
                    }
                    .buttonStyle(.borderedProminent)
                    .disabled(!(overrideActiveEnabled || overrideInactiveEnabled || overrideWidthEnabled || overrideGapEnabled || overrideStyleEnabled || overrideOrderEnabled))
                }
            }

            if !store.windowOverrides.isEmpty {
                SettingsCard("Active Window Overrides", subtitle: "Currently pinned per-window overrides.") {
                    ForEach(store.windowOverrides) { ov in
                        HStack {
                            VStack(alignment: .leading, spacing: 2) {
                                Text(verbatim: "\(ov.appName) · #\(ov.wid)")
                                    .font(.system(size: 13, weight: .semibold))
                                Text(ov.cliArguments().joined(separator: " "))
                                    .font(.system(size: 11, design: .monospaced))
                                    .foregroundStyle(.secondary)
                                    .lineLimit(1)
                            }
                            Spacer()
                            Button("Re-Apply") {
                                store.applyWindowOverride(ov)
                            }
                            .buttonStyle(.bordered)
                            .controlSize(.small)

                            Button("Clear") {
                                store.removeWindowOverride(ov)
                            }
                            .buttonStyle(.bordered)
                            .controlSize(.small)
                            .tint(.red)
                        }
                        .padding(.vertical, 4)
                    }
                }
            }
        }
        .onAppear {
            store.refreshOpenWindows()
        }
    }
}

// MARK: - 6. Presets & Config File Panel

struct PresetsAndConfigPanel: View {
    @ObservedObject var store: BordersAppStore
    @State private var newPresetName = ""
    @State private var newPresetSubtitle = ""
    @State private var isDropTargeted = false

    var body: some View {
        VStack(alignment: .leading, spacing: 16) {
            SettingsCard("Save Current Setup as Preset", subtitle: "Store your favorite color palettes and performance profiles for one-click switching.") {
                HStack(spacing: 8) {
                    TextField("Preset Name (e.g. Midnight Neon)", text: $newPresetName)
                        .textFieldStyle(.roundedBorder)
                    TextField("Short note (optional)", text: $newPresetSubtitle)
                        .textFieldStyle(.roundedBorder)
                    Button("Save Preset") {
                        store.saveCurrentAsPreset(name: newPresetName, subtitle: newPresetSubtitle)
                        newPresetName = ""
                        newPresetSubtitle = ""
                    }
                    .buttonStyle(.borderedProminent)
                    .disabled(newPresetName.trimmingCharacters(in: .whitespaces).isEmpty)
                }
            }

            if !store.customPresets.isEmpty {
                SettingsCard("Your Custom Presets") {
                    LazyVGrid(columns: [GridItem(.adaptive(minimum: 230), spacing: 12)], spacing: 12) {
                        ForEach(store.customPresets) { preset in
                            PresetCardView(preset: preset, onApply: {
                                store.applyPreset(preset)
                            }, onDelete: {
                                store.deleteCustomPreset(preset)
                            })
                        }
                    }
                }
            }

            SettingsCard("Curated Presets", subtitle: "Click any preset to apply it immediately.") {
                LazyVGrid(columns: [GridItem(.adaptive(minimum: 230), spacing: 12)], spacing: 12) {
                    ForEach(BorderPreset.builtIn) { preset in
                        PresetCardView(preset: preset, onApply: {
                            store.applyPreset(preset)
                        }, onDelete: nil)
                    }
                }
            }

            SettingsCard(
                "Configuration File (~/.config/borders/bordersrc)",
                subtitle: "Drop any bordersrc script here to import it, or save your settings directly to disk."
            ) {
                if let notice = store.configFileNotice {
                    Text(notice).font(.callout).foregroundStyle(.secondary)
                }
                HStack {
                    Toggle("Automatically sync changes to ~/.config/borders/bordersrc", isOn: $store.autoSaveBordersrc)
                        .font(.system(size: 12))
                    Spacer()
                    Button("Reload from Disk") {
                        store.reloadFromBordersrc()
                    }
                    .buttonStyle(.bordered)
                    .controlSize(.small)

                    Button("Copy CLI Command") {
                        store.copyCLICommand()
                    }
                    .buttonStyle(.bordered)
                    .controlSize(.small)

                    Button("Save bordersrc") {
                        store.saveToBordersrc()
                    }
                    .buttonStyle(.borderedProminent)
                    .controlSize(.small)
                }

                ScrollView(.horizontal, showsIndicators: true) {
                    Text(store.config.bordersrcContent(preferredBinaryPath: store.bundledBordersPath))
                        .font(.system(size: 11.5, design: .monospaced))
                        .textSelection(.enabled)
                        .padding(12)
                        .frame(maxWidth: .infinity, alignment: .leading)
                }
                .background(
                    RoundedRectangle(cornerRadius: 8, style: .continuous)
                        .fill(isDropTargeted ? Color.accentColor.opacity(0.1) : Color.primary.opacity(0.04))
                )
                .overlay(
                    RoundedRectangle(cornerRadius: 8, style: .continuous)
                        .strokeBorder(isDropTargeted ? Color.accentColor : Color.primary.opacity(0.1), lineWidth: isDropTargeted ? 1.5 : 0.5)
                )
                .onDrop(of: [.fileURL], isTargeted: $isDropTargeted) { providers in
                    guard let first = providers.first, first.canLoadObject(ofClass: URL.self) else { return false }
                    _ = first.loadObject(ofClass: URL.self) { url, _ in
                        if let url {
                            Task { @MainActor in
                                _ = store.importBordersrcFile(from: url)
                            }
                        }
                    }
                    return true
                }
            }
        }
    }
}

private struct PresetCardView: View {
    let preset: BorderPreset
    let onApply: () -> Void
    let onDelete: (() -> Void)?

    var body: some View {
        VStack(alignment: .leading, spacing: 8) {
            HStack(spacing: 8) {
                PresetColorSwatch(style: preset.config.activeColor)
                    .frame(width: 28, height: 28)

                VStack(alignment: .leading, spacing: 1) {
                    Text(preset.name)
                        .font(.system(size: 13, weight: .semibold))
                    Text("\(preset.config.style.title) · \(String(format: "%.1fpt", preset.config.width))")
                        .font(.system(size: 11))
                        .foregroundStyle(.secondary)
                }
                Spacer()
                if let onDelete {
                    Button(role: .destructive, action: onDelete) {
                        Image(systemName: "trash")
                            .font(.system(size: 11))
                    }
                    .buttonStyle(.borderless)
                }
            }

            Text(preset.subtitle)
                .font(.system(size: 11))
                .foregroundStyle(.secondary)
                .lineLimit(2)
                .frame(minHeight: 28, alignment: .topLeading)

            Button(action: onApply) {
                Text("Apply Preset")
                    .font(.system(size: 12, weight: .medium))
                    .frame(maxWidth: .infinity)
            }
            .buttonStyle(.bordered)
            .controlSize(.small)
        }
        .padding(12)
        .background(
            RoundedRectangle(cornerRadius: 8, style: .continuous)
                .fill(Color.primary.opacity(0.03))
        )
        .overlay(
            RoundedRectangle(cornerRadius: 8, style: .continuous)
                .strokeBorder(Color.primary.opacity(0.08), lineWidth: 0.5)
        )
    }
}

private struct PresetColorSwatch: View {
    let style: ColorStyleConfig

    var body: some View {
        RoundedRectangle(cornerRadius: 6, style: .continuous)
            .strokeBorder(swatchGradient, lineWidth: 3.5)
            .shadow(color: style.glow ? primaryColor.opacity(0.75) : .clear, radius: style.glow ? 4 : 0)
    }

    private var primaryColor: Color {
        switch style.mode {
        case .solid: return style.solidColor.swiftUIColor
        case .twoSide, .fourSide: return style.topColor.swiftUIColor
        case .gradient: return style.gradientStart.swiftUIColor
        }
    }

    private var swatchGradient: LinearGradient {
        switch style.mode {
        case .solid:
            return LinearGradient(colors: [style.solidColor.swiftUIColor], startPoint: .topLeading, endPoint: .bottomTrailing)
        case .twoSide:
            return LinearGradient(colors: [style.topColor.swiftUIColor, style.bottomColor.swiftUIColor], startPoint: .top, endPoint: .bottom)
        case .fourSide:
            return LinearGradient(
                colors: [style.topColor.swiftUIColor, style.rightColor.swiftUIColor, style.bottomColor.swiftUIColor, style.leftColor.swiftUIColor],
                startPoint: .topLeading,
                endPoint: .bottomTrailing
            )
        case .gradient:
            return LinearGradient(colors: [style.gradientStart.swiftUIColor, style.gradientEnd.swiftUIColor], startPoint: .topLeading, endPoint: .bottomTrailing)
        }
    }
}

// MARK: - 7. Daemon & Launch at Login Panel

struct DaemonAndLoginPanel: View {
    @ObservedObject var store: BordersAppStore

    var body: some View {
        VStack(alignment: .leading, spacing: 16) {
            // External Homebrew conflict alert
            if case .runningExternal(let pid, let path, let isBrew) = store.daemonState {
                HStack(alignment: .center, spacing: 12) {
                    Image(systemName: "exclamationmark.triangle.fill")
                        .font(.system(size: 20))
                        .foregroundStyle(.orange)
                    VStack(alignment: .leading, spacing: 3) {
                        Text(verbatim: isBrew
                            ? "External Homebrew borders Service Detected (PID \(pid))"
                            : "External borders Process Detected (PID \(pid))")
                            .font(.system(size: 13, weight: .semibold))
                        Text("Running from \(path). Switch to the bundled JankyBorders v1.9.0+ engine to unlock CoreAnimation layer rendering, focus fade, per-side colors, and gradient glow.")
                            .font(.system(size: 12))
                            .foregroundStyle(.secondary)
                    }
                    Spacer()
                    Button("Switch to Bundled Engine") {
                        store.switchFromExternalToBundledDaemon()
                    }
                    .buttonStyle(.borderedProminent)
                }
                .padding(14)
                .background(Color.orange.opacity(0.1))
                .clipShape(RoundedRectangle(cornerRadius: 10, style: .continuous))
                .overlay(
                    RoundedRectangle(cornerRadius: 10, style: .continuous)
                        .strokeBorder(Color.orange.opacity(0.3), lineWidth: 0.5)
                )
            }

            SettingsCard("Borders Background Daemon", subtitle: "Controls the lightweight C/SkyLight window border engine (git.felix.borders).") {
                HStack(spacing: 12) {
                    Circle()
                        .fill(statusColor)
                        .frame(width: 10, height: 10)
                    VStack(alignment: .leading, spacing: 2) {
                        Text(store.daemonState.statusLabel)
                            .font(.system(size: 14, weight: .semibold))
                        Text("Bundled Engine: \(store.bundledBordersPath)")
                            .font(.system(size: 11, design: .monospaced))
                            .foregroundStyle(.secondary)
                            .lineLimit(1)
                            .truncationMode(.middle)
                    }
                    Spacer()

                    if store.daemonState.isRunning {
                        Button("Restart") {
                            store.restartBundledDaemon()
                        }
                        .buttonStyle(.bordered)

                        Button("Stop Daemon") {
                            store.stopDaemon()
                        }
                        .buttonStyle(.bordered)
                        .tint(.red)
                    } else {
                        Button("Start Daemon") {
                            store.startBundledDaemon()
                        }
                        .buttonStyle(.borderedProminent)
                    }
                }
            }

            SettingsCard(
                "Launch on Login (ServiceManagement)",
                subtitle: "Automatically start JankyBorders when you sign in to your Mac."
            ) {
                VStack(alignment: .leading, spacing: 14) {
                    if store.daemonLoginRequiresApproval {
                        HStack(spacing: 10) {
                            Image(systemName: "exclamationmark.shield.fill")
                                .foregroundStyle(.orange)
                            Text("macOS requires approval in Login Items & Extensions before the background daemon can start at login.")
                                .font(.system(size: 12))
                            Spacer()
                            Button("Allow in Login Items…") {
                                SMAppService.openSystemSettingsLoginItems()
                            }
                            .buttonStyle(.borderedProminent)
                            .controlSize(.small)
                        }
                        .padding(10)
                        .background(Color.orange.opacity(0.1))
                        .clipShape(RoundedRectangle(cornerRadius: 8, style: .continuous))
                    }

                    Toggle(
                        isOn: Binding(
                            get: { store.daemonLoginEnabled || store.daemonLoginRequiresApproval },
                            set: { store.setDaemonLaunchAtLogin($0) }
                        )
                    ) {
                        VStack(alignment: .leading, spacing: 2) {
                            Text("Launch Borders Daemon at Login (Recommended)")
                                .font(.system(size: 13, weight: .semibold))
                            Text("Registers the bundled SMAppService agent (Contents/Library/LaunchAgents/\(BordersAppStore.daemonAgentPlistName)) with Interactive QoS and reads ~/.config/borders/bordersrc on login.")
                                .font(.system(size: 11))
                                .foregroundStyle(.secondary)
                        }
                    }

                    Divider()

                    HStack(spacing: 10) {
                        Button {
                            if FileManager.default.fileExists(atPath: store.bordersrcURL.path) {
                                NSWorkspace.shared.activateFileViewerSelecting([store.bordersrcURL])
                            } else {
                                NSWorkspace.shared.open(store.bordersrcURL.deletingLastPathComponent())
                            }
                        } label: {
                            Label("Show Config File in Finder", systemImage: "folder")
                        }
                        .buttonStyle(.bordered)
                        .controlSize(.small)

                        Button {
                            SMAppService.openSystemSettingsLoginItems()
                        } label: {
                            Label("Open macOS Login Items…", systemImage: "gearshape")
                        }
                        .buttonStyle(.bordered)
                        .controlSize(.small)
                    }
                }
            }
        }
    }

    private var statusColor: Color {
        switch store.daemonState {
        case .stopped, .unverified: return .secondary
        case .runningBundled: return .green
        case .runningExternal: return .orange
        }
    }
}
