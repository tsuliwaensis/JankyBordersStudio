// SPDX-License-Identifier: GPL-3.0-only
//
// Copyright (C) 2026 RHPT.
//
// This file is part of JankyBorders Studio, a front-end and fork of
// JankyBorders, and is licensed under the GNU General Public License v3.0.
// This program comes with ABSOLUTELY NO WARRANTY; see LICENSE for details.

import SwiftUI

// MARK: - Live Desktop Preview Stage

struct LiveBorderPreviewView: View {
    @ObservedObject var store: BordersAppStore
    @Environment(\.colorScheme) private var colorScheme

    var body: some View {
        let cfg = store.config
        let leftFocusLevel = store.previewFocusProgress
        let rightFocusLevel = 1.0 - store.previewFocusProgress

        ZStack(alignment: .bottom) {
            // Desktop wallpaper backdrop tuned separately for Light & Dark mode
            RoundedRectangle(cornerRadius: 10, style: .continuous)
                .fill(desktopWallpaperGradient)
                .overlay(
                    RoundedRectangle(cornerRadius: 10, style: .continuous)
                        .strokeBorder(Color.primary.opacity(colorScheme == .dark ? 0.14 : 0.08), lineWidth: 0.5)
                )

            // Simulated macOS Windows
            HStack(spacing: 26) {
                PreviewMiniWindow(
                    title: "Editor.swift",
                    subtitle: store.previewFocusedIndex == 0 ? "Focused Window" : "Inactive Window",
                    isFocused: store.previewFocusedIndex == 0,
                    focusLevel: leftFocusLevel,
                    config: cfg
                )
                .onTapGesture {
                    if store.previewFocusedIndex != 0 {
                        store.simulateFocusSwitch()
                    }
                }

                PreviewMiniWindow(
                    title: "Terminal — zsh",
                    subtitle: store.previewFocusedIndex == 1 ? "Focused Window" : "Inactive Window",
                    isFocused: store.previewFocusedIndex == 1,
                    focusLevel: rightFocusLevel,
                    config: cfg
                )
                .onTapGesture {
                    if store.previewFocusedIndex != 1 {
                        store.simulateFocusSwitch()
                    }
                }
            }
            .padding(.horizontal, 28)
            .padding(.top, 18)
            .padding(.bottom, 58)

            // Floating Preview Action & Telemetry Bar
            HStack(spacing: 8) {
                PreviewPillBadge(icon: cfg.paused ? "pause.circle" : "squareshape", text: cfg.paused ? "Paused" : cfg.style.title)
                PreviewPillBadge(icon: "ruler", text: String(format: "%.1fpt", cfg.width))
                PreviewPillBadge(icon: "square.3.layers.3d", text: cfg.layerRendererEffective ? "CALayer" : "CoreGraphics")
                if cfg.fadeDuration > 0 {
                    PreviewPillBadge(icon: "waveform.path.ecg", text: "\(Int(cfg.fadeDuration))ms Fade")
                }
                if cfg.activeOnly {
                    PreviewPillBadge(icon: "bolt.shield", text: "Active Only")
                } else if !cfg.inactiveBordersEnabled {
                    PreviewPillBadge(icon: "eye.slash", text: "Inactive Off")
                }

                Spacer()

                Button {
                    store.simulateFocusSwitch()
                } label: {
                    HStack(spacing: 5) {
                        Image(systemName: "arrow.left.arrow.right.square")
                        Text("Switch Focus")
                        Text("⌘T")
                            .font(.system(size: 10, weight: .medium, design: .monospaced))
                            .padding(.horizontal, 4)
                            .padding(.vertical, 1)
                            .background(Color.primary.opacity(0.1))
                            .clipShape(RoundedRectangle(cornerRadius: 3))
                    }
                    .font(.system(size: 11, weight: .medium))
                }
                .buttonStyle(.bordered)
                .controlSize(.small)
                .help("Click either preview window or press ⌘T to test focus & fade transitions")
            }
            .padding(.horizontal, 12)
            .padding(.vertical, 6)
            .background(.ultraThinMaterial)
            .clipShape(RoundedRectangle(cornerRadius: 8, style: .continuous))
            .overlay(
                RoundedRectangle(cornerRadius: 8, style: .continuous)
                    .strokeBorder(Color.primary.opacity(0.08), lineWidth: 0.5)
            )
            .padding(.horizontal, 10)
            .padding(.bottom, 8)
        }
        .frame(height: 204)
    }

    private var desktopWallpaperGradient: LinearGradient {
        if colorScheme == .dark {
            return LinearGradient(
                colors: [
                    Color(red: 0.11, green: 0.12, blue: 0.18),
                    Color(red: 0.15, green: 0.13, blue: 0.22),
                    Color(red: 0.09, green: 0.14, blue: 0.19)
                ],
                startPoint: .topLeading,
                endPoint: .bottomTrailing
            )
        } else {
            return LinearGradient(
                colors: [
                    Color(red: 0.87, green: 0.91, blue: 0.97),
                    Color(red: 0.93, green: 0.89, blue: 0.96),
                    Color(red: 0.86, green: 0.93, blue: 0.94)
                ],
                startPoint: .topLeading,
                endPoint: .bottomTrailing
            )
        }
    }
}

private struct PreviewPillBadge: View {
    let icon: String
    let text: String

    var body: some View {
        HStack(spacing: 4) {
            Image(systemName: icon)
                .font(.system(size: 10))
            Text(text)
                .font(.system(size: 11, weight: .medium))
        }
        .foregroundStyle(.secondary)
        .padding(.horizontal, 6)
        .padding(.vertical, 2)
        .background(Color.primary.opacity(0.05))
        .clipShape(RoundedRectangle(cornerRadius: 4, style: .continuous))
    }
}

// MARK: - Simulated macOS Window with Exact Border Rendering

private struct PreviewMiniWindow: View {
    let title: String
    let subtitle: String
    let isFocused: Bool
    let focusLevel: Double
    let config: BordersConfiguration
    @Environment(\.colorScheme) private var colorScheme

    private var windowCornerRadius: CGFloat {
        switch config.style {
        case .round: return 10
        case .uniform: return 9
        case .square: return 0
        }
    }

    private var shouldDrawBorder: Bool {
        if config.paused { return false }
        if config.activeOnly {
            return isFocused
        }
        if !config.inactiveBordersEnabled && !isFocused && focusLevel <= 0.001 {
            return false
        }
        return true
    }

    var body: some View {
        let visualWidth = min(14.0, max(1.5, config.width * 0.85))
        // Fit the outward stroke and gap between the two preview windows.
        let visualGap = min(10.0, config.gap * 0.85)
        let scale = config.gap > 0 ? min(1, 12 / (visualWidth + visualGap)) : 1
        let width = visualWidth * scale
        let inside = config.position == .inside
        let distance = visualGap * scale + width / 2
        let outset = inside ? -distance : (config.gap > 0 ? distance : 0)
        ZStack {
            // Window body
            VStack(spacing: 0) {
                // Titlebar with traffic lights
                HStack(spacing: 5) {
                    Circle()
                        .fill(isFocused ? Color(red: 1.0, green: 0.37, blue: 0.34) : Color.secondary.opacity(0.35))
                        .frame(width: 8, height: 8)
                    Circle()
                        .fill(isFocused ? Color(red: 1.0, green: 0.74, blue: 0.18) : Color.secondary.opacity(0.35))
                        .frame(width: 8, height: 8)
                    Circle()
                        .fill(isFocused ? Color(red: 0.16, green: 0.78, blue: 0.25) : Color.secondary.opacity(0.35))
                        .frame(width: 8, height: 8)

                    Spacer()
                    Text(title)
                        .font(.system(size: 10, weight: .medium))
                        .foregroundStyle(isFocused ? .primary : .secondary)
                    Spacer()
                    Spacer().frame(width: 26)
                }
                .padding(.horizontal, 10)
                .frame(height: 24)
                .background(colorScheme == .dark ? Color.white.opacity(0.05) : Color.black.opacity(0.03))

                Divider().opacity(0.4)

                // Mock content lines
                VStack(alignment: .leading, spacing: 6) {
                    Text(subtitle)
                        .font(.system(size: 11, weight: .semibold))
                        .foregroundStyle(isFocused ? .primary : .secondary)

                    RoundedRectangle(cornerRadius: 2)
                        .fill(Color.primary.opacity(0.12))
                        .frame(height: 5)
                    RoundedRectangle(cornerRadius: 2)
                        .fill(Color.primary.opacity(0.08))
                        .frame(width: 110, height: 5)
                    RoundedRectangle(cornerRadius: 2)
                        .fill(Color.accentColor.opacity(isFocused ? 0.28 : 0.1))
                        .frame(width: 76, height: 5)
                }
                .frame(maxWidth: .infinity, maxHeight: .infinity, alignment: .topLeading)
                .padding(10)
            }
            .background(
                ZStack {
                    Color(nsColor: colorScheme == .dark ? NSColor(white: 0.15, alpha: 0.94) : NSColor(white: 0.99, alpha: 0.95))
                    if !config.paused && config.backgroundEnabled && config.effectiveOrder == .below {
                        config.backgroundColor.solidColor.swiftUIColor
                    }
                }
            )
            .clipShape(RoundedRectangle(cornerRadius: 10, style: .continuous))
            .shadow(color: .black.opacity(colorScheme == .dark ? 0.35 : 0.14), radius: 10, y: 4)

            // Rendered JankyBorders frame
            if shouldDrawBorder {
                PreviewBorderStrokeCanvas(
                    inactiveStyle: config.effectiveInactiveColor,
                    activeStyle: config.activeColor,
                    t: config.activeOnly ? 1.0 : focusLevel,
                    strokeWidth: width,
                    cornerRadius: windowCornerRadius == 0 ? 0 : max(0, windowCornerRadius + outset),
                    inside: inside,
                    hasGap: config.gap > 0
                )
                .padding(-(outset + width / 2))
            }
        }
        .contentShape(Rectangle())
    }
}

private struct PreviewBorderStrokeCanvas: View {
    let inactiveStyle: ColorStyleConfig
    let activeStyle: ColorStyleConfig
    let t: Double
    let strokeWidth: CGFloat
    let cornerRadius: CGFloat
    let inside: Bool
    let hasGap: Bool

    private var glowStrength: Double {
        (inactiveStyle.glow ? (1.0 - t) : 0.0) + (activeStyle.glow ? t : 0.0)
    }

    private var dominantGlowColor: Color {
        let style = t >= 0.5 ? activeStyle : inactiveStyle
        switch style.mode {
        case .solid:
            return style.solidColor.swiftUIColor
        case .twoSide:
            return Self.lerpARGB(style.topColor, style.bottomColor, t: 0.5).swiftUIColor
        case .fourSide:
            return style.topColor.swiftUIColor
        case .gradient:
            return Self.lerpARGB(style.gradientStart, style.gradientEnd, t: 0.5).swiftUIColor
        }
    }

    var body: some View {
        Canvas { context, size in
            let inset = strokeWidth / 2.0
            let rect = CGRect(x: inset, y: inset, width: max(1, size.width - strokeWidth), height: max(1, size.height - strokeWidth))
            let roundedPath = Path(roundedRect: rect, cornerRadius: cornerRadius)

            let usesGradient = (inactiveStyle.mode == .gradient || activeStyle.mode == .gradient)
            if usesGradient {
                let g1 = Self.asGradient(inactiveStyle)
                let g2 = Self.asGradient(activeStyle)
                let cStart = Self.lerpARGB(g1.start, g2.start, t: t).swiftUIColor
                let cEnd = Self.lerpARGB(g1.end, g2.end, t: t).swiftUIColor
                let dir = (activeStyle.mode == .gradient ? activeStyle.gradientDirection : inactiveStyle.gradientDirection)

                let startPt = dir == .topLeftToBottomRight ? CGPoint(x: 0, y: 0) : CGPoint(x: size.width, y: 0)
                let endPt = dir == .topLeftToBottomRight ? CGPoint(x: size.width, y: size.height) : CGPoint(x: 0, y: size.height)

                context.stroke(
                    roundedPath,
                    with: .linearGradient(
                        Gradient(colors: [cStart, cEnd]),
                        startPoint: startPt,
                        endPoint: endPt
                    ),
                    lineWidth: strokeWidth
                )
            } else {
                let fromSides = Self.expandedSides(inactiveStyle)
                let toSides = Self.expandedSides(activeStyle)
                let mixedSides = (0..<4).map { i in
                    Self.lerpARGB(fromSides[i], toSides[i], t: t)
                }

                // Uniform fast path
                if mixedSides[0] == mixedSides[1] && mixedSides[1] == mixedSides[2] && mixedSides[2] == mixedSides[3] {
                    if mixedSides[0].alpha > 0 {
                        context.stroke(roundedPath, with: .color(mixedSides[0].swiftUIColor), lineWidth: strokeWidth)
                    }
                } else {
                    // Per-side 45° mitered trapezoid clipping (matching src/misc/drawing.h)
                    for sideIndex in 0..<4 where mixedSides[sideIndex].alpha > 0 {
                        var sideCtx = context
                        let clipPath = Self.miterClipPath(for: sideIndex, in: CGRect(origin: .zero, size: size))
                        sideCtx.clip(to: clipPath)
                        sideCtx.stroke(roundedPath, with: .color(mixedSides[sideIndex].swiftUIColor), lineWidth: strokeWidth)
                    }
                }
            }
        }
        .shadow(
            color: glowStrength > 0.01 ? dominantGlowColor.opacity(0.75 * glowStrength) : .clear,
            radius: glowStrength > 0.01 ? 9.0 : 0.0
        )
        .clipShape(GlowClip(width: strokeWidth, radius: cornerRadius, inside: inside, hasGap: hasGap),
                   style: FillStyle(eoFill: true))
    }

    // Match the renderer’s clear gap and the unpainted center of an inset stroke.
    private struct GlowClip: Shape {
        let width: CGFloat
        let radius: CGFloat
        let inside: Bool
        let hasGap: Bool

        func path(in rect: CGRect) -> Path {
            var path = Path(inside && hasGap ? rect : rect.insetBy(dx: -32, dy: -32))
            if hasGap || inside {
                path.addRoundedRect(in: rect.insetBy(dx: width, dy: width),
                                    cornerSize: CGSize(width: max(0, radius - width / 2),
                                                       height: max(0, radius - width / 2)))
            }
            return path
        }
    }

    private static func expandedSides(_ cfg: ColorStyleConfig) -> [ARGBColor] {
        switch cfg.mode {
        case .solid:
            return [cfg.solidColor, cfg.solidColor, cfg.solidColor, cfg.solidColor]
        case .twoSide:
            return [cfg.topColor, .transparent, cfg.bottomColor, .transparent]
        case .fourSide:
            return [cfg.topColor, cfg.rightColor, cfg.bottomColor, cfg.leftColor]
        case .gradient:
            return [cfg.gradientStart, cfg.gradientStart, cfg.gradientEnd, cfg.gradientEnd]
        }
    }

    private static func asGradient(_ cfg: ColorStyleConfig) -> (start: ARGBColor, end: ARGBColor) {
        switch cfg.mode {
        case .gradient:
            return (cfg.gradientStart, cfg.gradientEnd)
        case .solid:
            return (cfg.solidColor, cfg.solidColor)
        case .twoSide, .fourSide:
            return (cfg.topColor, cfg.bottomColor)
        }
    }

    private static func lerpARGB(_ a: ARGBColor, _ b: ARGBColor, t: Double) -> ARGBColor {
        let clamped = min(1.0, max(0.0, t))
        let aAlpha = Double(a.alpha) / 255.0
        let bAlpha = Double(b.alpha) / 255.0
        let outAlpha = aAlpha + (bAlpha - aAlpha) * clamped
        guard outAlpha > 0.001 else { return .transparent }

        // Premultiplied-alpha interpolation matching colors_lerp in src/misc/drawing.h
        let rPremul = (Double(a.red) * aAlpha) * (1.0 - clamped) + (Double(b.red) * bAlpha) * clamped
        let gPremul = (Double(a.green) * aAlpha) * (1.0 - clamped) + (Double(b.green) * bAlpha) * clamped
        let bPremul = (Double(a.blue) * aAlpha) * (1.0 - clamped) + (Double(b.blue) * bAlpha) * clamped

        return ARGBColor(
            alpha: UInt8(clamping: Int((outAlpha * 255.0).rounded())),
            red: UInt8(clamping: Int((rPremul / outAlpha).rounded())),
            green: UInt8(clamping: Int((gPremul / outAlpha).rounded())),
            blue: UInt8(clamping: Int((bPremul / outAlpha).rounded()))
        )
    }

    private static func miterClipPath(for side: Int, in rect: CGRect) -> Path {
        let w = rect.width
        let h = rect.height
        let m = min(w, h) / 2.0
        var p = Path()
        // SwiftUI Canvas origin is top-left (0,0): 0=Top, 1=Right, 2=Bottom, 3=Left
        switch side {
        case 0: // Top
            p.move(to: CGPoint(x: 0, y: 0))
            p.addLine(to: CGPoint(x: w, y: 0))
            p.addLine(to: CGPoint(x: w - m, y: m))
            p.addLine(to: CGPoint(x: m, y: m))
        case 1: // Right
            p.move(to: CGPoint(x: w, y: 0))
            p.addLine(to: CGPoint(x: w, y: h))
            p.addLine(to: CGPoint(x: w - m, y: h - m))
            p.addLine(to: CGPoint(x: w - m, y: m))
        case 2: // Bottom
            p.move(to: CGPoint(x: w, y: h))
            p.addLine(to: CGPoint(x: 0, y: h))
            p.addLine(to: CGPoint(x: m, y: h - m))
            p.addLine(to: CGPoint(x: w - m, y: h - m))
        default: // Left
            p.move(to: CGPoint(x: 0, y: h))
            p.addLine(to: CGPoint(x: 0, y: 0))
            p.addLine(to: CGPoint(x: m, y: m))
            p.addLine(to: CGPoint(x: m, y: h - m))
        }
        p.closeSubpath()
        return p
    }
}
