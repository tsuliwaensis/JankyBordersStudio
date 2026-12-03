// SPDX-License-Identifier: GPL-3.0-only
//
// Copyright (C) 2026 RHPT.
//
// This file is part of JankyBorders Studio, a front-end and fork of
// JankyBorders, and is licensed under the GNU General Public License v3.0.
// This program comes with ABSOLUTELY NO WARRANTY; see LICENSE for details.

import AppKit
import SwiftUI

// MARK: - Shared System Color Panel Bridge

@MainActor
final class SystemColorPanelCoordinator: NSObject {
    static let shared = SystemColorPanelCoordinator()

    private var onColorPicked: ((ARGBColor) -> Void)?
    private var isUpdatingPanelProgrammatically = false

    func openSystemColorPanel(initialColor: ARGBColor, onChange: @escaping (ARGBColor) -> Void) {
        self.onColorPicked = onChange
        let panel = NSColorPanel.shared
        panel.showsAlpha = true
        panel.isContinuous = true
        panel.setTarget(self)
        panel.setAction(#selector(panelColorDidChange(_:)))

        isUpdatingPanelProgrammatically = true
        panel.color = initialColor.nsColor
        isUpdatingPanelProgrammatically = false

        NSApp.activate(ignoringOtherApps: true)
        panel.makeKeyAndOrderFront(nil)
    }

    @objc private func panelColorDidChange(_ sender: NSColorPanel) {
        guard !isUpdatingPanelProgrammatically else { return }
        onColorPicked?(ARGBColor(nsColor: sender.color))
    }
}

// MARK: - Native AppKit NSColorWell Wrapper

struct NativeSystemColorWell: NSViewRepresentable {
    @Binding var color: ARGBColor

    func makeCoordinator() -> Coordinator {
        Coordinator(color: $color)
    }

    func makeNSView(context: Context) -> NSColorWell {
        let well: NSColorWell
        if #available(macOS 13.0, *) {
            well = NSColorWell(style: .default)
        } else {
            well = NSColorWell()
        }
        well.supportsAlpha = true
        well.isContinuous = true
        well.color = color.nsColor
        well.target = context.coordinator
        well.action = #selector(Coordinator.wellColorChanged(_:))
        well.toolTip = "Click to open macOS System Color Picker (supports drag & drop between color wells)"
        return well
    }

    func updateNSView(_ nsView: NSColorWell, context: Context) {
        context.coordinator.colorBinding = $color
        let current = ARGBColor(nsColor: nsView.color)
        if current != color {
            context.coordinator.isUpdatingFromSwiftUI = true
            nsView.color = color.nsColor
            context.coordinator.isUpdatingFromSwiftUI = false
        }
    }

    final class Coordinator: NSObject {
        var colorBinding: Binding<ARGBColor>
        var isUpdatingFromSwiftUI = false

        init(color: Binding<ARGBColor>) {
            self.colorBinding = color
        }

        @MainActor @objc func wellColorChanged(_ sender: NSColorWell) {
            guard !isUpdatingFromSwiftUI else { return }
            NSColorPanel.shared.showsAlpha = true
            let updated = ARGBColor(nsColor: sender.color)
            if colorBinding.wrappedValue != updated {
                colorBinding.wrappedValue = updated
            }
        }
    }
}

// MARK: - Single ARGB Color Row Editor (System Color Picker + Hex + Opacity)

struct ARGBColorRowEditor: View {
    let label: String
    @Binding var color: ARGBColor

    @State private var hexDraft: String = ""
    @FocusState private var isHexFocused: Bool

    var body: some View {
        VStack(alignment: .leading, spacing: 6) {
            HStack(spacing: 10) {
                Text(label)
                    .font(.system(size: 13, weight: .medium))
                    .foregroundStyle(.primary)
                    .frame(minWidth: 110, alignment: .leading)

                NativeSystemColorWell(color: $color)
                    .frame(width: 44, height: 26)

                Button {
                    let binding = $color
                    SystemColorPanelCoordinator.shared.openSystemColorPanel(initialColor: color) { picked in
                        binding.wrappedValue = picked
                    }
                } label: {
                    Label("Color Panel", systemImage: "paintpalette")
                        .font(.system(size: 11, weight: .medium))
                }
                .buttonStyle(.bordered)
                .controlSize(.small)
                .help("Open the macOS System Color Picker (Wheel, Sliders, Palettes & Eyedropper)")

                Spacer(minLength: 4)

                TextField("0xAARRGGBB", text: $hexDraft)
                    .font(.system(size: 12, weight: .regular, design: .monospaced))
                    .textFieldStyle(.roundedBorder)
                    .frame(width: 108)
                    .focused($isHexFocused)
                    .onSubmit {
                        commitHexDraft()
                    }
                    .onChange(of: isHexFocused) { _, focused in
                        if !focused {
                            commitHexDraft()
                        }
                    }

                Button {
                    NSPasteboard.general.clearContents()
                    NSPasteboard.general.setString(color.hexString, forType: .string)
                } label: {
                    Image(systemName: "doc.on.doc")
                        .font(.system(size: 11))
                }
                .buttonStyle(.borderless)
                .help("Copy \(color.hexString)")
            }

            HStack(spacing: 8) {
                Text("Opacity")
                    .font(.system(size: 11))
                    .foregroundStyle(.secondary)
                    .frame(width: 52, alignment: .leading)

                Slider(
                    value: Binding(
                        get: { color.opacityPercentage },
                        set: { newPct in
                            var updated = color
                            updated.opacityPercentage = newPct
                            color = updated
                        }
                    ),
                    in: 0...100,
                    step: 1
                )
                .controlSize(.small)

                Text("\(Int(color.opacityPercentage.rounded()))%")
                    .font(.system(size: 11, design: .monospaced))
                    .foregroundStyle(.secondary)
                    .frame(width: 38, alignment: .trailing)
            }
            .padding(.leading, 120)
        }
        .onAppear {
            hexDraft = color.hexString
        }
        .onChange(of: color) { _, newValue in
            if !isHexFocused {
                hexDraft = newValue.hexString
            }
        }
    }

    private func commitHexDraft() {
        if let parsed = ARGBColor.parse(hexDraft) {
            color = parsed
            hexDraft = parsed.hexString
        } else {
            hexDraft = color.hexString
        }
    }
}

// MARK: - Complete Color Style Card Editor (Solid / 2-Side / 4-Side / Gradient + Glow)

struct ColorStyleCardEditor: View {
    let title: String
    let subtitle: String
    let cliFlagName: String
    let allowGradient: Bool
    @Binding var styleConfig: ColorStyleConfig

    private var availableModes: [BorderColorFillMode] {
        allowGradient ? BorderColorFillMode.allCases : [.solid, .twoSide, .fourSide]
    }

    var body: some View {
        VStack(alignment: .leading, spacing: 14) {
            HStack(alignment: .firstTextBaseline) {
                VStack(alignment: .leading, spacing: 2) {
                    Text(title)
                        .font(.system(size: 15, weight: .semibold))
                    Text(subtitle)
                        .font(.system(size: 12))
                        .foregroundStyle(.secondary)
                }

                Spacer()

                Toggle(isOn: $styleConfig.glow) {
                    Label("Outer Glow", systemImage: styleConfig.glow ? "sparkles" : "sparkle")
                        .font(.system(size: 12, weight: .medium))
                }
                .toggleStyle(.switch)
                .controlSize(.small)
                .help("Wraps color expression in glow(...)")
            }

            // Fill Mode Picker
            VStack(alignment: .leading, spacing: 6) {
                Picker("Fill Mode", selection: $styleConfig.mode) {
                    ForEach(availableModes) { mode in
                        Text(mode.title).tag(mode)
                    }
                }
                .pickerStyle(.segmented)
                .labelsHidden()

                Text(styleConfig.mode.subtitle)
                    .font(.system(size: 11))
                    .foregroundStyle(.secondary)
            }

            Divider()

            // Mode-specific color pickers
            Group {
                switch styleConfig.mode {
                case .solid:
                    ARGBColorRowEditor(label: "Border Color", color: $styleConfig.solidColor)

                case .twoSide:
                    VStack(alignment: .leading, spacing: 12) {
                        ARGBColorRowEditor(label: "Top Edge", color: $styleConfig.topColor)
                        Divider().opacity(0.5)
                        ARGBColorRowEditor(label: "Bottom Edge", color: $styleConfig.bottomColor)

                        HStack {
                            Spacer()
                            Button("Match Bottom to Top") {
                                styleConfig.bottomColor = styleConfig.topColor
                            }
                            .buttonStyle(.bordered)
                            .controlSize(.small)

                            Button("Swap Top & Bottom") {
                                let tmp = styleConfig.topColor
                                styleConfig.topColor = styleConfig.bottomColor
                                styleConfig.bottomColor = tmp
                            }
                            .buttonStyle(.bordered)
                            .controlSize(.small)
                        }
                    }

                case .fourSide:
                    VStack(alignment: .leading, spacing: 10) {
                        ARGBColorRowEditor(label: "Top Edge", color: $styleConfig.topColor)
                        Divider().opacity(0.5)
                        ARGBColorRowEditor(label: "Right Edge", color: $styleConfig.rightColor)
                        Divider().opacity(0.5)
                        ARGBColorRowEditor(label: "Bottom Edge", color: $styleConfig.bottomColor)
                        Divider().opacity(0.5)
                        ARGBColorRowEditor(label: "Left Edge", color: $styleConfig.leftColor)

                        HStack {
                            Text("Tip: Set any side's opacity to 0% to leave that edge undrawn.")
                                .font(.system(size: 11))
                                .foregroundStyle(.secondary)
                            Spacer()
                            Button("Copy Top to All Sides") {
                                styleConfig.rightColor = styleConfig.topColor
                                styleConfig.bottomColor = styleConfig.topColor
                                styleConfig.leftColor = styleConfig.topColor
                            }
                            .buttonStyle(.bordered)
                            .controlSize(.small)
                        }
                    }

                case .gradient:
                    VStack(alignment: .leading, spacing: 12) {
                        HStack {
                            Text("Direction")
                                .font(.system(size: 13, weight: .medium))
                                .frame(width: 110, alignment: .leading)

                            Picker("Direction", selection: $styleConfig.gradientDirection) {
                                ForEach(GradientDirection.allCases) { dir in
                                    Text(dir.title).tag(dir)
                                }
                            }
                            .pickerStyle(.segmented)
                            .labelsHidden()

                            Button {
                                styleConfig.swapGradientEndpoints()
                            } label: {
                                Label("Swap", systemImage: "arrow.left.arrow.right")
                                    .font(.system(size: 11))
                            }
                            .buttonStyle(.bordered)
                            .controlSize(.small)
                            .help("Swap gradient start and end colors")
                        }

                        Divider().opacity(0.5)

                        ARGBColorRowEditor(
                            label: styleConfig.gradientDirection == .topLeftToBottomRight ? "Top-Left" : "Top-Right",
                            color: $styleConfig.gradientStart
                        )
                        Divider().opacity(0.5)
                        ARGBColorRowEditor(
                            label: styleConfig.gradientDirection == .topLeftToBottomRight ? "Bottom-Right" : "Bottom-Left",
                            color: $styleConfig.gradientEnd
                        )
                    }
                }
            }

            // Live generated CLI token preview
            HStack(spacing: 8) {
                Image(systemName: "terminal")
                    .font(.system(size: 11))
                    .foregroundStyle(.secondary)
                Text("\(cliFlagName)=\(styleConfig.cliValue(allowGradient: allowGradient))")
                    .font(.system(size: 11, design: .monospaced))
                    .foregroundStyle(.secondary)
                    .lineLimit(1)
                    .truncationMode(.middle)
                Spacer()
                Button("Copy Flag") {
                    let flag = "\(cliFlagName)=\(styleConfig.cliValue(allowGradient: allowGradient))"
                    NSPasteboard.general.clearContents()
                    NSPasteboard.general.setString(BordersConfiguration.shellQuote(flag), forType: .string)
                }
                .buttonStyle(.borderless)
                .font(.system(size: 11, weight: .medium))
            }
            .padding(.horizontal, 10)
            .padding(.vertical, 6)
            .background(Color.primary.opacity(0.04))
            .clipShape(RoundedRectangle(cornerRadius: 6, style: .continuous))
        }
        .padding(16)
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
