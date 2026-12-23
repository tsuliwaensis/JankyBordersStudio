// SPDX-License-Identifier: GPL-3.0-only
//
// Copyright (C) 2026 RHPT.
//
// This file is part of JankyBorders Studio, a front-end and fork of
// JankyBorders, and is licensed under the GNU General Public License v3.0.
// This program comes with ABSOLUTELY NO WARRANTY; see LICENSE for details.

import AppKit
import Foundation
import SwiftUI

// MARK: - ARGB Color (0xAARRGGBB)

struct ARGBColor: Codable, Equatable, Hashable, Sendable {
    var alpha: UInt8
    var red: UInt8
    var green: UInt8
    var blue: UInt8

    init(alpha: UInt8 = 0xFF, red: UInt8, green: UInt8, blue: UInt8) {
        self.alpha = alpha
        self.red = red
        self.green = green
        self.blue = blue
    }

    init(argb: UInt32) {
        self.alpha = UInt8((argb >> 24) & 0xFF)
        self.red = UInt8((argb >> 16) & 0xFF)
        self.green = UInt8((argb >> 8) & 0xFF)
        self.blue = UInt8(argb & 0xFF)
    }

    init(nsColor: NSColor) {
        let converted = nsColor.usingColorSpace(.sRGB) ?? nsColor
        var r: CGFloat = 0
        var g: CGFloat = 0
        var b: CGFloat = 0
        var a: CGFloat = 1
        converted.getRed(&r, green: &g, blue: &b, alpha: &a)
        self.alpha = UInt8(clamping: Int((a * 255.0).rounded()))
        self.red = UInt8(clamping: Int((r * 255.0).rounded()))
        self.green = UInt8(clamping: Int((g * 255.0).rounded()))
        self.blue = UInt8(clamping: Int((b * 255.0).rounded()))
    }

    var uint32Value: UInt32 {
        (UInt32(alpha) << 24) | (UInt32(red) << 16) | (UInt32(green) << 8) | UInt32(blue)
    }

    var hexString: String {
        String(format: "0x%02x%02x%02x%02x", alpha, red, green, blue)
    }

    var uppercaseHexString: String {
        String(format: "0x%02X%02X%02X%02X", alpha, red, green, blue)
    }

    var nsColor: NSColor {
        NSColor(
            srgbRed: CGFloat(red) / 255.0,
            green: CGFloat(green) / 255.0,
            blue: CGFloat(blue) / 255.0,
            alpha: CGFloat(alpha) / 255.0
        )
    }

    var swiftUIColor: Color {
        Color(nsColor: nsColor)
    }

    var opacityPercentage: Double {
        get { (Double(alpha) / 255.0) * 100.0 }
        set {
            let clamped = min(100.0, max(0.0, newValue))
            alpha = UInt8((clamped / 100.0 * 255.0).rounded())
        }
    }

    static func parse(_ raw: String) -> ARGBColor? {
        let trimmed = raw.trimmingCharacters(in: .whitespacesAndNewlines)
        var hex = trimmed
        if hex.lowercased().hasPrefix("0x") {
            hex = String(hex.dropFirst(2))
        } else if hex.hasPrefix("#") {
            hex = String(hex.dropFirst(1))
        }

        if hex.count == 8, let val = UInt32(hex, radix: 16) {
            return ARGBColor(argb: val)
        } else if hex.count == 6, let rgb = UInt32(hex, radix: 16) {
            return ARGBColor(argb: 0xFF00_0000 | rgb)
        }
        return nil
    }

    static let defaultActive = ARGBColor(argb: 0xFFE1_E3E4)
    static let defaultInactive = ARGBColor(argb: 0xFF41_4550)
    static let transparent = ARGBColor(argb: 0x0000_0000)
}

// MARK: - Color Fill Modes & Gradients

enum BorderColorFillMode: String, CaseIterable, Codable, Identifiable, Sendable {
    case solid = "solid"
    case twoSide = "two_side"
    case fourSide = "four_side"
    case gradient = "gradient"

    var id: String { rawValue }

    var title: String {
        switch self {
        case .solid: return "Solid"
        case .twoSide: return "2-Side"
        case .fourSide: return "4-Side"
        case .gradient: return "Gradient"
        }
    }

    var subtitle: String {
        switch self {
        case .solid: return "Uniform color around all four edges"
        case .twoSide: return "Top & bottom strokes only (left & right transparent)"
        case .fourSide: return "Independent Top, Right, Bottom, and Left mitered edges"
        case .gradient: return "Smooth diagonal linear gradient across window bounds"
        }
    }
}

enum GradientDirection: String, CaseIterable, Codable, Identifiable, Sendable {
    case topLeftToBottomRight = "tl_br"
    case topRightToBottomLeft = "tr_bl"

    var id: String { rawValue }

    var title: String {
        switch self {
        case .topLeftToBottomRight: return "Top-Left ↘ Bottom-Right"
        case .topRightToBottomLeft: return "Top-Right ↙ Bottom-Left"
        }
    }

    var shortLabel: String {
        switch self {
        case .topLeftToBottomRight: return "TL ↘ BR"
        case .topRightToBottomLeft: return "TR ↙ BL"
        }
    }
}

struct ColorStyleConfig: Codable, Equatable, Sendable {
    var mode: BorderColorFillMode
    var glow: Bool

    var solidColor: ARGBColor

    // Per-side colors (clockwise: top, right, bottom, left)
    var topColor: ARGBColor
    var rightColor: ARGBColor
    var bottomColor: ARGBColor
    var leftColor: ARGBColor

    // Gradient endpoints
    var gradientDirection: GradientDirection
    var gradientStart: ARGBColor
    var gradientEnd: ARGBColor

    init(
        mode: BorderColorFillMode = .solid,
        glow: Bool = false,
        solidColor: ARGBColor = .defaultActive,
        topColor: ARGBColor? = nil,
        rightColor: ARGBColor? = nil,
        bottomColor: ARGBColor? = nil,
        leftColor: ARGBColor? = nil,
        gradientDirection: GradientDirection = .topLeftToBottomRight,
        gradientStart: ARGBColor = ARGBColor(argb: 0xFFCBA6F7),
        gradientEnd: ARGBColor = ARGBColor(argb: 0xFF89B4FA)
    ) {
        self.mode = mode
        self.glow = glow
        self.solidColor = solidColor
        self.topColor = topColor ?? solidColor
        self.rightColor = rightColor ?? ARGBColor(argb: 0xFF89B4FA)
        self.bottomColor = bottomColor ?? ARGBColor(argb: 0xFF94E2D5)
        self.leftColor = leftColor ?? ARGBColor(argb: 0xFFF9E2AF)
        self.gradientDirection = gradientDirection
        self.gradientStart = gradientStart
        self.gradientEnd = gradientEnd
    }

    func cliValue(allowGradient: Bool = true) -> String {
        let effectiveMode = (!allowGradient && mode == .gradient) ? .solid : mode
        let inner: String
        switch effectiveMode {
        case .solid:
            inner = solidColor.hexString
        case .twoSide:
            inner = "\(topColor.hexString),\(bottomColor.hexString)"
        case .fourSide:
            inner = "\(topColor.hexString),\(rightColor.hexString),\(bottomColor.hexString),\(leftColor.hexString)"
        case .gradient:
            switch gradientDirection {
            case .topLeftToBottomRight:
                inner = "gradient(top_left=\(gradientStart.hexString),bottom_right=\(gradientEnd.hexString))"
            case .topRightToBottomLeft:
                inner = "gradient(top_right=\(gradientStart.hexString),bottom_left=\(gradientEnd.hexString))"
            }
        }
        return glow ? "glow(\(inner))" : inner
    }

    /// First color the daemon stores (colors[0]): solid color, top edge, or gradient start.
    var firstColor: ARGBColor {
        switch mode {
        case .solid: return solidColor
        case .twoSide, .fourSide: return topColor
        case .gradient: return gradientStart
        }
    }

    /// True when every drawn color is fully transparent (nothing visible, glow included).
    var isInvisible: Bool {
        switch mode {
        case .solid: return solidColor.alpha == 0
        case .twoSide: return topColor.alpha == 0 && bottomColor.alpha == 0
        case .fourSide:
            return [topColor, rightColor, bottomColor, leftColor].allSatisfy { $0.alpha == 0 }
        case .gradient: return gradientStart.alpha == 0 && gradientEnd.alpha == 0
        }
    }

    mutating func swapGradientEndpoints() {
        let tmp = gradientStart
        gradientStart = gradientEnd
        gradientEnd = tmp
    }

    static func parse(_ rawValue: String) -> ColorStyleConfig? {
        var text = rawValue.trimmingCharacters(in: .whitespacesAndNewlines)
        var isGlow = false

        if text.hasPrefix("glow(") && text.hasSuffix(")") {
            isGlow = true
            text = String(text.dropFirst(5).dropLast(1)).trimmingCharacters(in: .whitespaces)
        }

        if text.hasPrefix("gradient(") && text.hasSuffix(")") {
            let body = String(text.dropFirst(9).dropLast(1))
            let parts = body.split(separator: ",").map { $0.trimmingCharacters(in: .whitespaces) }
            guard parts.count == 2 else { return nil }

            if parts[0].hasPrefix("top_left="), parts[1].hasPrefix("bottom_right=") {
                guard
                    let c1 = ARGBColor.parse(String(parts[0].dropFirst("top_left=".count))),
                    let c2 = ARGBColor.parse(String(parts[1].dropFirst("bottom_right=".count)))
                else { return nil }
                return ColorStyleConfig(
                    mode: .gradient,
                    glow: isGlow,
                    solidColor: c1,
                    gradientDirection: .topLeftToBottomRight,
                    gradientStart: c1,
                    gradientEnd: c2
                )
            } else if parts[0].hasPrefix("top_right="), parts[1].hasPrefix("bottom_left=") {
                guard
                    let c1 = ARGBColor.parse(String(parts[0].dropFirst("top_right=".count))),
                    let c2 = ARGBColor.parse(String(parts[1].dropFirst("bottom_left=".count)))
                else { return nil }
                return ColorStyleConfig(
                    mode: .gradient,
                    glow: isGlow,
                    solidColor: c1,
                    gradientDirection: .topRightToBottomLeft,
                    gradientStart: c1,
                    gradientEnd: c2
                )
            }
            return nil
        }

        let colorTokens = text.split(separator: ",").map { String($0).trimmingCharacters(in: .whitespaces) }
        let parsedColors = colorTokens.compactMap { ARGBColor.parse($0) }
        guard parsedColors.count == colorTokens.count else { return nil }

        switch parsedColors.count {
        case 1:
            return ColorStyleConfig(mode: .solid, glow: isGlow, solidColor: parsedColors[0])
        case 2:
            return ColorStyleConfig(
                mode: .twoSide,
                glow: isGlow,
                solidColor: parsedColors[0],
                topColor: parsedColors[0],
                rightColor: .transparent,
                bottomColor: parsedColors[1],
                leftColor: .transparent
            )
        case 4:
            return ColorStyleConfig(
                mode: .fourSide,
                glow: isGlow,
                solidColor: parsedColors[0],
                topColor: parsedColors[0],
                rightColor: parsedColors[1],
                bottomColor: parsedColors[2],
                leftColor: parsedColors[3]
            )
        default:
            return nil
        }
    }
}

// MARK: - Core Border Options

enum BorderStyleOption: String, CaseIterable, Codable, Identifiable, Sendable {
    case round = "round"
    case uniform = "uniform"
    case square = "square"

    var id: String { rawValue }

    var title: String {
        switch self {
        case .round: return "Round"
        case .uniform: return "Uniform"
        case .square: return "Square"
        }
    }

    var subtitle: String {
        switch self {
        case .round: return "Matches each macOS window's native corner radius"
        case .uniform: return "Consistent 9pt corners with inner fill at zero gap"
        case .square: return "Sharp 90° corners, even on rounded windows"
        }
    }

    var symbolName: String {
        switch self {
        case .round: return "app"
        case .uniform: return "squareshape"
        case .square: return "rectangle"
        }
    }

    static func fromToken(_ value: String) -> BorderStyleOption? {
        switch value {
        case "round", "r": return .round
        case "uniform", "u": return .uniform
        case "square", "s": return .square
        default: return nil
        }
    }
}

enum BorderPositionOption: String, CaseIterable, Codable, Identifiable, Sendable {
    case outside, inside, automatic = "auto"

    var id: String { rawValue }

    var title: String {
        switch self {
        case .outside: return "Outside"
        case .inside: return "Inside"
        case .automatic: return "Automatic"
        }
    }

    var subtitle: String {
        switch self {
        case .outside: return "Draw the border around the window. Edges at the display boundary may be clipped."
        case .inside: return "Draw all four edges inside the window. The gap is measured inward from the window edge."
        case .automatic: return "Move only clipped edges inside. Inset borders draw above the window without a background fill."
        }
    }
}

enum BorderOrderOption: String, CaseIterable, Codable, Identifiable, Sendable {
    case below = "below"
    case above = "above"

    var id: String { rawValue }

    var title: String {
        switch self {
        case .below: return "Below Window"
        case .above: return "Above Window"
        }
    }

    var subtitle: String {
        switch self {
        case .below: return "Drawn behind the target window frame (supports background tint)"
        case .above: return "Pinned above focused window at sub_level + 1 with zero flicker"
        }
    }
}

enum RendererOption: String, CaseIterable, Codable, Identifiable, Sendable {
    case cg = "cg"
    case layer = "layer"

    var id: String { rawValue }

    var title: String {
        switch self {
        case .cg: return "CoreGraphics"
        case .layer: return "CoreAnimation Layer"
        }
    }

    var subtitle: String {
        switch self {
        case .cg: return "Default · Each border is stacked directly with its own window. Uses a small backing surface per border."
        case .layer: return "Backing-store-free, but macOS stacks these border windows above all other windows. Only used while inactive borders are invisible (or Active Window Only is on); otherwise borders fall back to CoreGraphics."
        }
    }
}

// MARK: - Complete Configuration

struct BordersConfiguration: Codable, Equatable, Sendable {
    var style: BorderStyleOption = .round
    var order: BorderOrderOption = .below
    var width: Double = 5.0
    var gap: Double = 0.0
    var paused = false
    var position: BorderPositionOption = .outside
    var hidpi: Bool = true
    var renderer: RendererOption = .cg
    var activeOnly: Bool = false
    var axFocus: Bool = false
    var fadeDuration: Double = 150.0

    var activeColor: ColorStyleConfig = ColorStyleConfig(
        mode: .solid,
        glow: false,
        solidColor: ARGBColor(argb: 0xFFE1E3E4)
    )

    var inactiveBordersEnabled: Bool = true
    var inactiveColor: ColorStyleConfig = ColorStyleConfig(
        mode: .solid,
        glow: false,
        solidColor: ARGBColor(argb: 0xFF414550)
    )

    var backgroundEnabled: Bool = false
    var backgroundColor: ColorStyleConfig = ColorStyleConfig(
        mode: .solid,
        glow: false,
        solidColor: ARGBColor(argb: 0x22000000)
    )

    var blacklist: [String] = []
    var whitelist: [String] = []

    init(
        style: BorderStyleOption = .round,
        order: BorderOrderOption = .below,
        position: BorderPositionOption = .outside,
        width: Double = 5.0,
        gap: Double = 0.0,
        hidpi: Bool = true,
        renderer: RendererOption = .cg,
        activeOnly: Bool = false,
        axFocus: Bool = false,
        fadeDuration: Double = 150.0,
        activeColor: ColorStyleConfig = ColorStyleConfig(
            mode: .solid,
            glow: false,
            solidColor: ARGBColor(argb: 0xFFE1E3E4)
        ),
        inactiveBordersEnabled: Bool = true,
        inactiveColor: ColorStyleConfig = ColorStyleConfig(
            mode: .solid,
            glow: false,
            solidColor: ARGBColor(argb: 0xFF414550)
        ),
        backgroundEnabled: Bool = false,
        backgroundColor: ColorStyleConfig = ColorStyleConfig(
            mode: .solid,
            glow: false,
            solidColor: ARGBColor(argb: 0x22000000)
        ),
        blacklist: [String] = [],
        whitelist: [String] = []
    ) {
        self.style = style
        self.order = order
        self.position = position
        self.width = width
        self.gap = gap
        self.hidpi = hidpi
        self.renderer = renderer
        self.activeOnly = activeOnly
        self.axFocus = axFocus
        self.fadeDuration = fadeDuration
        self.activeColor = activeColor
        self.inactiveBordersEnabled = inactiveBordersEnabled
        self.inactiveColor = inactiveColor
        self.backgroundEnabled = backgroundEnabled
        self.backgroundColor = backgroundColor
        self.blacklist = blacklist
        self.whitelist = whitelist
    }

    enum CodingKeys: String, CodingKey {
        case style, order, width, gap, paused, position, autoPosition, hidpi, renderer, activeOnly, axFocus, fadeDuration
        case activeColor, inactiveBordersEnabled, inactiveColor
        case backgroundEnabled, backgroundColor, blacklist, whitelist
    }

    init(from decoder: Decoder) throws {
        let c = try decoder.container(keyedBy: CodingKeys.self)
        let defaults = BordersConfiguration()
        style = try c.decodeIfPresent(BorderStyleOption.self, forKey: .style) ?? defaults.style
        order = try c.decodeIfPresent(BorderOrderOption.self, forKey: .order) ?? defaults.order
        width = try c.decodeIfPresent(Double.self, forKey: .width) ?? defaults.width
        paused = try c.decodeIfPresent(Bool.self, forKey: .paused) ?? false
        // Drafts and presets written before explicit placement used a Boolean.
        position = try c.decodeIfPresent(BorderPositionOption.self, forKey: .position)
            ?? (c.decodeIfPresent(Bool.self, forKey: .autoPosition) == true ? .automatic : .outside)
        gap = max(0, try c.decodeIfPresent(Double.self, forKey: .gap) ?? defaults.gap)
        hidpi = try c.decodeIfPresent(Bool.self, forKey: .hidpi) ?? defaults.hidpi
        renderer = try c.decodeIfPresent(RendererOption.self, forKey: .renderer) ?? defaults.renderer
        activeOnly = try c.decodeIfPresent(Bool.self, forKey: .activeOnly) ?? defaults.activeOnly
        axFocus = try c.decodeIfPresent(Bool.self, forKey: .axFocus) ?? defaults.axFocus
        fadeDuration = try c.decodeIfPresent(Double.self, forKey: .fadeDuration) ?? defaults.fadeDuration
        activeColor = try c.decodeIfPresent(ColorStyleConfig.self, forKey: .activeColor) ?? defaults.activeColor
        let decodedInactiveColor = try c.decodeIfPresent(ColorStyleConfig.self, forKey: .inactiveColor) ?? defaults.inactiveColor
        let decodedEnabled = try c.decodeIfPresent(Bool.self, forKey: .inactiveBordersEnabled) ?? !decodedInactiveColor.isInvisible
        inactiveBordersEnabled = decodedEnabled
        if !decodedEnabled && decodedInactiveColor.isInvisible {
            let fc = decodedInactiveColor.firstColor
            if (fc.uint32Value & 0x00FF_FFFF) != 0 {
                inactiveColor = ColorStyleConfig(
                    mode: .solid,
                    glow: decodedInactiveColor.glow,
                    solidColor: ARGBColor(alpha: 0x66, red: fc.red, green: fc.green, blue: fc.blue)
                )
            } else {
                inactiveColor = ColorStyleConfig(mode: .solid, glow: false, solidColor: ARGBColor(argb: 0x66414550))
            }
        } else {
            inactiveColor = decodedInactiveColor
        }
        backgroundEnabled = try c.decodeIfPresent(Bool.self, forKey: .backgroundEnabled) ?? defaults.backgroundEnabled
        backgroundColor = try c.decodeIfPresent(ColorStyleConfig.self, forKey: .backgroundColor) ?? defaults.backgroundColor
        blacklist = try c.decodeIfPresent([String].self, forKey: .blacklist) ?? defaults.blacklist
        whitelist = try c.decodeIfPresent([String].self, forKey: .whitelist) ?? defaults.whitelist
    }

    func encode(to encoder: Encoder) throws {
        var c = encoder.container(keyedBy: CodingKeys.self)
        try c.encode(style, forKey: .style)
        try c.encode(order, forKey: .order)
        try c.encode(width, forKey: .width)
        try c.encode(gap, forKey: .gap)
        try c.encode(paused, forKey: .paused)
        try c.encode(position, forKey: .position)
        try c.encode(hidpi, forKey: .hidpi)
        try c.encode(renderer, forKey: .renderer)
        try c.encode(activeOnly, forKey: .activeOnly)
        try c.encode(axFocus, forKey: .axFocus)
        try c.encode(fadeDuration, forKey: .fadeDuration)
        try c.encode(activeColor, forKey: .activeColor)
        try c.encode(inactiveBordersEnabled, forKey: .inactiveBordersEnabled)
        try c.encode(inactiveColor, forKey: .inactiveColor)
        try c.encode(backgroundEnabled, forKey: .backgroundEnabled)
        try c.encode(backgroundColor, forKey: .backgroundColor)
        try c.encode(blacklist, forKey: .blacklist)
        try c.encode(whitelist, forKey: .whitelist)
    }

    var effectiveInactiveColor: ColorStyleConfig {
        inactiveBordersEnabled
            ? inactiveColor
            : ColorStyleConfig(mode: .solid, glow: false, solidColor: .transparent)
    }

    // Retain the requested order when Inside temporarily overrides it.
    var effectiveOrder: BorderOrderOption { position == .inside ? .above : order }

    /// Mirrors `settings_layer_allowed` in src/border.h: the daemon only uses
    /// CoreAnimation layer windows while inactive borders cannot be seen.
    var layerRendererEffective: Bool {
        guard renderer == .layer, position != .inside else { return false }
        if activeOnly { return true }
        if backgroundEnabled && order == .below && backgroundColor.firstColor.alpha > 0 {
            return false
        }
        return effectiveInactiveColor.isInvisible
    }

    func validateFilters() throws {
        if (blacklist + whitelist).contains(where: { $0.contains(",") }) {
            throw StudioError("Remove the comma-containing app filter before applying or saving.")
        }
    }

    func cliArguments() -> [String] {
        var args: [String] = []
        args.append("style=\(style.rawValue)")
        // Keep the selected shape in a paused configuration for Resume.
        if paused { args.append("style=none") }
        // Keep Outside compatible with configurations generated before Inside.
        args.append(position == .outside ? "position=default" : "position=\(position.rawValue)")
        args.append("order=\(order.rawValue)")
        args.append(String(format: "width=%.1f", width))
        args.append("gap=\(gap)")
        args.append("hidpi=\(hidpi ? "on" : "off")")
        args.append("renderer=\(renderer.rawValue)")
        args.append("active_only=\(activeOnly ? "on" : "off")")
        args.append("ax_focus=\(axFocus ? "on" : "off")")
        args.append(String(format: "fade_duration=%.0f", max(0.0, fadeDuration)))
        args.append("active_color=\(activeColor.cliValue(allowGradient: true))")
        args.append("inactive_color=\(effectiveInactiveColor.cliValue(allowGradient: true))")

        if backgroundEnabled {
            args.append("background_color=\(backgroundColor.cliValue(allowGradient: false))")
        } else {
            args.append("background_color=0x00000000")
        }

        args.append("blacklist=\(blacklist.joined(separator: ","))")
        args.append("whitelist=\(whitelist.joined(separator: ","))")
        return args
    }

    static func shellQuote(_ arg: String) -> String {
        let escaped = arg.replacingOccurrences(of: "'", with: "'\\''")
        return "'\(escaped)'"
    }

    func shellCommand(binaryPath: String = "borders") -> String {
        let cmd = Self.shellQuote(binaryPath)
        let args = cliArguments().map(Self.shellQuote).joined(separator: " ")
        return "\(cmd) \(args)"
    }

    func bordersrcContent(preferredBinaryPath: String? = nil) -> String {
        var lines: [String] = [
            "#!/bin/bash",
            "# Generated by JankyBorders Studio",
            "",
            "options=("
        ]

        for arg in cliArguments() {
            // Skip empty filter lists in bordersrc unless needed to keep file clean,
            // though passing them explicitly ensures runtime reloads clear old filters.
            lines.append("  \(Self.shellQuote(arg))")
        }

        lines.append(")")
        lines.append("")
        if let preferredBinaryPath {
            lines.append("BORDERS_BIN=\(Self.shellQuote(preferredBinaryPath))")
            lines.append("if [ -x \"$BORDERS_BIN\" ]; then")
            lines.append("  \"$BORDERS_BIN\" \"${options[@]}\"")
            lines.append("elif [ -x \"/Applications/JankyBorders Studio.app/Contents/MacOS/borders\" ]; then")
            lines.append("  \"/Applications/JankyBorders Studio.app/Contents/MacOS/borders\" \"${options[@]}\"")
            lines.append("else")
            lines.append("  borders \"${options[@]}\"")
            lines.append("fi")
        } else {
            lines.append("borders \"${options[@]}\"")
        }
        lines.append("")
        return lines.joined(separator: "\n")
    }

    static func parseBordersrc(_ content: String) -> BordersConfiguration? {
        let tokens = extractOptionTokens(from: content)
        guard !tokens.isEmpty else { return nil }

        var config = BordersConfiguration()
        // Default unset values to JankyBorders binary defaults when importing minimal bordersrc files
        config.width = 4.0
        config.hidpi = false
        config.fadeDuration = 0.0
        config.inactiveBordersEnabled = false
        config.inactiveColor = ColorStyleConfig(mode: .solid, glow: false, solidColor: ARGBColor(argb: 0x66414550))

        var matchedAny = false

        for token in tokens {
            if token.hasPrefix("active_color=") {
                let val = String(token.dropFirst("active_color=".count))
                if let parsed = ColorStyleConfig.parse(val) {
                    config.activeColor = parsed
                    matchedAny = true
                }
            } else if token.hasPrefix("inactive_color=") {
                let val = String(token.dropFirst("inactive_color=".count))
                if let parsed = ColorStyleConfig.parse(val) {
                    if parsed.isInvisible {
                        config.inactiveBordersEnabled = false
                        let fc = parsed.firstColor
                        if (fc.uint32Value & 0x00FF_FFFF) != 0 {
                            config.inactiveColor = ColorStyleConfig(
                                mode: .solid,
                                glow: parsed.glow,
                                solidColor: ARGBColor(alpha: 0x66, red: fc.red, green: fc.green, blue: fc.blue)
                            )
                        } else {
                            config.inactiveColor = ColorStyleConfig(mode: .solid, glow: false, solidColor: ARGBColor(argb: 0x66414550))
                        }
                    } else {
                        config.inactiveBordersEnabled = true
                        config.inactiveColor = parsed
                    }
                    matchedAny = true
                }
            } else if token.hasPrefix("background_color=") {
                let val = String(token.dropFirst("background_color=".count))
                if let parsed = ColorStyleConfig.parse(val), parsed.mode != .gradient {
                    let fc = parsed.firstColor
                    config.backgroundEnabled = fc.alpha > 0
                    config.backgroundColor = ColorStyleConfig(
                        mode: .solid,
                        glow: parsed.glow,
                        solidColor: fc.alpha > 0 ? fc : ARGBColor(argb: 0x22000000)
                    )
                    matchedAny = true
                }
            } else if token.hasPrefix("style=") {
                let val = String(token.dropFirst("style=".count))
                if val == "none" || val == "n" {
                    config.paused = true
                    matchedAny = true
                } else if let parsed = BorderStyleOption.fromToken(val) {
                    config.style = parsed
                    config.paused = false
                    matchedAny = true
                }
            } else if token.hasPrefix("position=") {
                let value = String(token.dropFirst("position=".count))
                guard let position = BorderPositionOption(rawValue: value == "default" ? "outside" : value) else { continue }
                config.position = position
                matchedAny = true
            } else if token.hasPrefix("order=") {
                switch token.dropFirst("order=".count) {
                case "above", "a": config.order = .above
                case "below", "b": config.order = .below
                default: continue
                }
                matchedAny = true
            } else if token.hasPrefix("width=") {
                if let w = Double(token.dropFirst("width=".count)), Float(w).isFinite, w > 0 {
                    config.width = max(0.5, min(64.0, w))
                    matchedAny = true
                }
            } else if token.hasPrefix("gap=") {
                if let value = Double(token.dropFirst("gap=".count)), Float(value).isFinite {
                    config.gap = max(0, value)
                    matchedAny = true
                }
            } else if token == "hidpi=on" || token == "hidpi=off" {
                config.hidpi = (token == "hidpi=on")
                matchedAny = true
            } else if token == "renderer=layer" || token == "renderer=cg" {
                config.renderer = (token == "renderer=cg") ? .cg : .layer
                matchedAny = true
            } else if token == "active_only=on" || token == "active_only=off" {
                config.activeOnly = (token == "active_only=on")
                matchedAny = true
            } else if token == "ax_focus=on" || token == "ax_focus=off" {
                config.axFocus = (token == "ax_focus=on")
                matchedAny = true
            } else if token.hasPrefix("fade_duration=") {
                if let f = Double(token.dropFirst("fade_duration=".count)), f.isFinite, f >= 0 {
                    config.fadeDuration = f
                    matchedAny = true
                }
            } else if token.hasPrefix("blacklist=") {
                let raw = String(token.dropFirst("blacklist=".count))
                config.blacklist = raw.split(separator: ",").map { String($0) }.filter { !$0.isEmpty }
                matchedAny = true
            } else if token.hasPrefix("whitelist=") {
                let raw = String(token.dropFirst("whitelist=".count))
                config.whitelist = raw.split(separator: ",").map { String($0) }.filter { !$0.isEmpty }
                matchedAny = true
            }
        }

        return matchedAny ? config : nil
    }

    private static func extractOptionTokens(from content: String) -> [String] {
        let characters = Array(content)
        var tokens: [String] = []
        var word = ""
        var quote: Character?
        var started = false
        var literalParens = 0
        var index = 0

        func finishWord() {
            if started { tokens.append(word) }
            word = ""
            started = false
        }

        while index < characters.count {
            let ch = characters[index]
            index += 1
            if quote == nil && ch == "#" && !started {
                while index < characters.count && !characters[index].isNewline { index += 1 }
                continue
            }
            if ch == "\\" && quote != "'" && index < characters.count {
                let next = characters[index]
                if quote == nil || ["\"", "\\", "$", "`"].contains(next) || next.isNewline {
                    index += 1
                    if !next.isNewline {
                        word.append(next)
                        started = true
                    }
                    continue
                }
            }
            if let delimiter = quote {
                if ch == delimiter { quote = nil } else { word.append(ch) }
            } else if ch == "'" || ch == "\"" {
                quote = ch
                started = true
            } else if ch.isWhitespace {
                finishWord()
            } else if ch == "(" && word == "options=" {
                word = ""
                started = false
            } else if ch == ")" && literalParens == 0 {
                finishWord()
            } else {
                if ch == "(" { literalParens += 1 }
                if ch == ")" { literalParens -= 1 }
                word.append(ch)
                started = true
            }
        }
        guard quote == nil else { return [] }
        finishWord()
        return tokens
    }
}

// MARK: - Per-Window Override (apply-to=<wid>)

struct OpenWindowInfo: Identifiable, Equatable, Hashable {
    let wid: UInt32
    let appName: String
    let windowTitle: String
    let boundsDescription: String

    var id: UInt32 { wid }

    var displayLabel: String {
        if windowTitle.isEmpty {
            return "\(appName) — #\(wid)"
        }
        return "\(appName) · \(windowTitle) (#\(wid))"
    }
}

struct WindowOverrideConfig: Identifiable, Codable, Equatable, Sendable {
    var wid: UInt32
    var ownerPID: Int32?
    var ownerStarted: Date?
    var appName: String
    var windowTitle: String
    var overrideActiveColor: Bool
    var activeColor: ColorStyleConfig
    var overrideInactiveColor: Bool = false
    var inactiveBordersEnabled: Bool = true
    var inactiveColor: ColorStyleConfig
    var overrideWidth: Bool
    var width: Double
    var gap: Double? // nil inherits the global gap, zero explicitly removes it
    var overrideStyle: Bool
    var style: BorderStyleOption
    var overrideOrder: Bool
    var order: BorderOrderOption

    var id: UInt32 { wid }

    init(
        wid: UInt32,
        appName: String,
        windowTitle: String,
        overrideActiveColor: Bool = true,
        activeColor: ColorStyleConfig,
        overrideInactiveColor: Bool = false,
        inactiveBordersEnabled: Bool = true,
        inactiveColor: ColorStyleConfig,
        overrideWidth: Bool,
        width: Double,
        gap: Double? = nil,
        overrideStyle: Bool,
        style: BorderStyleOption,
        overrideOrder: Bool,
        order: BorderOrderOption
    ) {
        self.wid = wid
        self.appName = appName
        self.windowTitle = windowTitle
        self.overrideActiveColor = overrideActiveColor
        self.activeColor = activeColor
        self.overrideInactiveColor = overrideInactiveColor
        self.inactiveBordersEnabled = inactiveBordersEnabled
        self.inactiveColor = inactiveColor
        self.overrideWidth = overrideWidth
        self.width = width
        self.gap = gap
        self.overrideStyle = overrideStyle
        self.style = style
        self.overrideOrder = overrideOrder
        self.order = order
    }

    enum CodingKeys: String, CodingKey {
        case wid, ownerPID, ownerStarted, appName, windowTitle, overrideActiveColor, activeColor
        case overrideInactiveColor, inactiveBordersEnabled, inactiveColor
        case overrideWidth, width, gap, overrideStyle, style, overrideOrder, order
    }

    init(from decoder: Decoder) throws {
        let c = try decoder.container(keyedBy: CodingKeys.self)
        wid = try c.decode(UInt32.self, forKey: .wid)
        ownerPID = try c.decodeIfPresent(Int32.self, forKey: .ownerPID)
        ownerStarted = try c.decodeIfPresent(Date.self, forKey: .ownerStarted)
        appName = try c.decode(String.self, forKey: .appName)
        windowTitle = try c.decode(String.self, forKey: .windowTitle)
        overrideActiveColor = try c.decodeIfPresent(Bool.self, forKey: .overrideActiveColor) ?? true
        activeColor = try c.decode(ColorStyleConfig.self, forKey: .activeColor)
        overrideInactiveColor = try c.decodeIfPresent(Bool.self, forKey: .overrideInactiveColor) ?? true
        inactiveBordersEnabled = try c.decodeIfPresent(Bool.self, forKey: .inactiveBordersEnabled) ?? true
        inactiveColor = try c.decode(ColorStyleConfig.self, forKey: .inactiveColor)
        overrideWidth = try c.decode(Bool.self, forKey: .overrideWidth)
        width = try c.decode(Double.self, forKey: .width)
        gap = try c.decodeIfPresent(Double.self, forKey: .gap)
        overrideStyle = try c.decode(Bool.self, forKey: .overrideStyle)
        style = try c.decode(BorderStyleOption.self, forKey: .style)
        overrideOrder = try c.decode(Bool.self, forKey: .overrideOrder)
        order = try c.decode(BorderOrderOption.self, forKey: .order)
    }

    func cliArguments() -> [String] {
        var args = ["apply-to=\(wid)"]
        if let ownerPID { args.append("owner-pid=\(ownerPID)") }
        if overrideActiveColor { args.append("active_color=\(activeColor.cliValue(allowGradient: true))") }
        if overrideInactiveColor {
            let value = inactiveBordersEnabled ? inactiveColor.cliValue(allowGradient: true) : "0x00000000"
            args.append("inactive_color=\(value)")
        }
        if overrideWidth {
            args.append(String(format: "width=%.1f", width))
        }
        if let gap { args.append("gap=\(gap)") }
        if overrideStyle {
            args.append("style=\(style.rawValue)")
        }
        if overrideOrder {
            args.append("order=\(order.rawValue)")
        }
        return args
    }
}

// MARK: - Presets

struct BorderPreset: Identifiable, Codable, Equatable, Sendable {
    var id: String
    var name: String
    var subtitle: String
    var isBuiltIn: Bool
    var config: BordersConfiguration

    static let builtIn: [BorderPreset] = [
        BorderPreset(
            id: "builtin-classic",
            name: "Classic Silver",
            subtitle: "Clean Apple-inspired neutral border with subtle inactive frame",
            isBuiltIn: true,
            config: BordersConfiguration(
                style: .round,
                order: .below,
                width: 4.5,
                hidpi: true,
                renderer: .cg,
                activeOnly: false,
                axFocus: false,
                fadeDuration: 140,
                activeColor: ColorStyleConfig(mode: .solid, glow: false, solidColor: ARGBColor(argb: 0xFFE1E3E4)),
                inactiveColor: ColorStyleConfig(mode: .solid, glow: false, solidColor: ARGBColor(argb: 0x66414550))
            )
        ),
        BorderPreset(
            id: "builtin-cyber-glow",
            name: "Aurora Gradient Glow",
            subtitle: "Glowing diagonal violet-to-sky gradient with smooth 180ms focus fade",
            isBuiltIn: true,
            config: BordersConfiguration(
                style: .round,
                order: .above,
                width: 5.0,
                hidpi: true,
                renderer: .cg,
                activeOnly: false,
                axFocus: false,
                fadeDuration: 180,
                activeColor: ColorStyleConfig(
                    mode: .gradient,
                    glow: true,
                    solidColor: ARGBColor(argb: 0xFFCBA6F7),
                    gradientDirection: .topLeftToBottomRight,
                    gradientStart: ARGBColor(argb: 0xFFCBA6F7),
                    gradientEnd: ARGBColor(argb: 0xFF89B4FA)
                ),
                inactiveColor: ColorStyleConfig(mode: .solid, glow: false, solidColor: ARGBColor(argb: 0x55313244))
            )
        ),
        BorderPreset(
            id: "builtin-warm-amber",
            name: "Warm Amber",
            subtitle: "Rich golden-bronze accent border with soft outer glow",
            isBuiltIn: true,
            config: BordersConfiguration(
                style: .round,
                order: .below,
                width: 6.0,
                hidpi: true,
                renderer: .layer,
                activeOnly: false,
                axFocus: false,
                fadeDuration: 160,
                activeColor: ColorStyleConfig(mode: .solid, glow: true, solidColor: ARGBColor(argb: 0xFFC59353)),
                inactiveBordersEnabled: false,
                inactiveColor: ColorStyleConfig(mode: .solid, glow: false, solidColor: ARGBColor(argb: 0x66414550))
            )
        ),
        BorderPreset(
            id: "builtin-horizon-split",
            name: "Horizon 2-Side Split",
            subtitle: "Top & bottom glowing bars with open left and right edges",
            isBuiltIn: true,
            config: BordersConfiguration(
                style: .round,
                order: .above,
                width: 5.0,
                hidpi: true,
                renderer: .cg,
                activeOnly: false,
                axFocus: false,
                fadeDuration: 200,
                activeColor: ColorStyleConfig(
                    mode: .twoSide,
                    glow: true,
                    solidColor: ARGBColor(argb: 0xFFFF6B6B),
                    topColor: ARGBColor(argb: 0xFFFF6B6B),
                    rightColor: .transparent,
                    bottomColor: ARGBColor(argb: 0xFF4ECDC4),
                    leftColor: .transparent
                ),
                inactiveColor: ColorStyleConfig(
                    mode: .twoSide,
                    glow: false,
                    solidColor: ARGBColor(argb: 0x5545475A),
                    topColor: ARGBColor(argb: 0x5545475A),
                    rightColor: .transparent,
                    bottomColor: ARGBColor(argb: 0x55313244),
                    leftColor: .transparent
                )
            )
        ),
        BorderPreset(
            id: "builtin-prism-four",
            name: "Prism 4-Side Miter",
            subtitle: "Distinct clockwise per-side colors meeting at 45° mitered corners",
            isBuiltIn: true,
            config: BordersConfiguration(
                style: .uniform,
                order: .above,
                width: 5.5,
                hidpi: true,
                renderer: .cg,
                activeOnly: false,
                axFocus: false,
                fadeDuration: 150,
                activeColor: ColorStyleConfig(
                    mode: .fourSide,
                    glow: false,
                    solidColor: ARGBColor(argb: 0xFFFF595E),
                    topColor: ARGBColor(argb: 0xFFFF595E),
                    rightColor: ARGBColor(argb: 0xFFFFCA3A),
                    bottomColor: ARGBColor(argb: 0xFF8AC926),
                    leftColor: ARGBColor(argb: 0xFF1982C4)
                ),
                inactiveColor: ColorStyleConfig(mode: .solid, glow: false, solidColor: ARGBColor(argb: 0x44414550))
            )
        ),
        BorderPreset(
            id: "builtin-emerald-minimal",
            name: "Emerald Active-Only",
            subtitle: "Ultra-lean single border instance following only the focused window",
            isBuiltIn: true,
            config: BordersConfiguration(
                style: .round,
                order: .above,
                width: 4.5,
                hidpi: true,
                renderer: .layer,
                activeOnly: true,
                axFocus: false,
                fadeDuration: 0,
                activeColor: ColorStyleConfig(mode: .solid, glow: true, solidColor: ARGBColor(argb: 0xFF30D158)),
                inactiveBordersEnabled: false,
                inactiveColor: ColorStyleConfig(mode: .solid, glow: false, solidColor: ARGBColor(argb: 0x66414550))
            )
        )
    ]
}
