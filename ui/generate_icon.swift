// SPDX-License-Identifier: GPL-3.0-only
//
// Copyright (C) 2026 RHPT.
//
// This file is part of JankyBorders Studio, a front-end and fork of
// JankyBorders, and is licensed under the GNU General Public License v3.0.
// This program comes with ABSOLUTELY NO WARRANTY; see LICENSE for details.

import AppKit
import CoreGraphics
import Foundation

guard CommandLine.arguments.count >= 2 else {
    fputs("Usage: swift generate_icon.swift <output.icns>\n", stderr)
    exit(1)
}

let outputICNSPath = CommandLine.arguments[1]
let tempIconset = URL(fileURLWithPath: NSTemporaryDirectory())
    .appendingPathComponent("JankyBorders_\(ProcessInfo.processInfo.processIdentifier).iconset")

try FileManager.default.createDirectory(at: tempIconset, withIntermediateDirectories: true)
defer { try? FileManager.default.removeItem(at: tempIconset) }

func renderIconPNG(pixelSize: Int) -> Data? {
    let cs = CGColorSpaceCreateDeviceRGB()
    guard let ctx = CGContext(
        data: nil,
        width: pixelSize,
        height: pixelSize,
        bitsPerComponent: 8,
        bytesPerRow: 0,
        space: cs,
        bitmapInfo: CGImageAlphaInfo.premultipliedLast.rawValue
    ) else { return nil }

    let s = CGFloat(pixelSize)
    ctx.setAllowsAntialiasing(true)
    ctx.setShouldAntialias(true)

    // macOS squircle inset
    let pad = s * 0.08
    let bgRect = CGRect(x: pad, y: pad, width: s - 2 * pad, height: s - 2 * pad)
    let bgRadius = bgRect.width * 0.225
    let bgPath = CGPath(roundedRect: bgRect, cornerWidth: bgRadius, cornerHeight: bgRadius, transform: nil)

    // Rich dark slate background gradient
    ctx.saveGState()
    ctx.addPath(bgPath)
    ctx.clip()
    let bgColors = [
        CGColor(srgbRed: 0.14, green: 0.15, blue: 0.23, alpha: 1.0),
        CGColor(srgbRed: 0.07, green: 0.08, blue: 0.13, alpha: 1.0)
    ] as CFArray
    if let grad = CGGradient(colorsSpace: cs, colors: bgColors, locations: [0.0, 1.0]) {
        ctx.drawLinearGradient(
            grad,
            start: CGPoint(x: bgRect.minX, y: bgRect.maxY),
            end: CGPoint(x: bgRect.maxX, y: bgRect.minY),
            options: []
        )
    }
    ctx.restoreGState()

    // Inner stylized macOS window with glowing gradient border
    let winInset = s * 0.21
    let winRect = CGRect(x: winInset, y: winInset, width: s - 2 * winInset, height: s - 2 * winInset)
    let winRadius = winRect.width * 0.18
    let winPath = CGPath(roundedRect: winRect, cornerWidth: winRadius, cornerHeight: winRadius, transform: nil)

    // Window fill
    ctx.saveGState()
    ctx.setFillColor(CGColor(srgbRed: 0.13, green: 0.14, blue: 0.20, alpha: 0.96))
    ctx.addPath(winPath)
    ctx.fillPath()
    ctx.restoreGState()

    // Traffic light dots near top-left of inner window
    let dotRadius = max(1.0, s * 0.022)
    let dotY = winRect.maxY - s * 0.075
    let dotStartX = winRect.minX + s * 0.075
    let dotSpacing = s * 0.062
    let dotColors: [CGColor] = [
        CGColor(srgbRed: 1.0, green: 0.37, blue: 0.34, alpha: 1.0),
        CGColor(srgbRed: 1.0, green: 0.74, blue: 0.18, alpha: 1.0),
        CGColor(srgbRed: 0.16, green: 0.78, blue: 0.25, alpha: 1.0)
    ]
    for (idx, dc) in dotColors.enumerated() {
        let cx = dotStartX + CGFloat(idx) * dotSpacing
        ctx.setFillColor(dc)
        ctx.fillEllipse(in: CGRect(x: cx - dotRadius, y: dotY - dotRadius, width: dotRadius * 2, height: dotRadius * 2))
    }

    // Outer glow + gradient stroke around the inner window
    let strokeWidth = max(1.5, s * 0.048)
    ctx.saveGState()
    ctx.setShadow(
        offset: .zero,
        blur: s * 0.055,
        color: CGColor(srgbRed: 0.62, green: 0.55, blue: 0.98, alpha: 0.9)
    )
    ctx.setLineWidth(strokeWidth)
    ctx.setStrokeColor(CGColor(srgbRed: 0.70, green: 0.58, blue: 0.98, alpha: 0.85))
    ctx.addPath(winPath)
    ctx.strokePath()
    ctx.restoreGState()

    ctx.saveGState()
    ctx.setLineWidth(strokeWidth)
    ctx.addPath(winPath)
    ctx.replacePathWithStrokedPath()
    ctx.clip()
    let borderColors = [
        CGColor(srgbRed: 0.80, green: 0.65, blue: 0.97, alpha: 1.0),
        CGColor(srgbRed: 0.54, green: 0.71, blue: 0.98, alpha: 1.0),
        CGColor(srgbRed: 0.58, green: 0.89, blue: 0.83, alpha: 1.0)
    ] as CFArray
    if let borderGrad = CGGradient(colorsSpace: cs, colors: borderColors, locations: [0.0, 0.55, 1.0]) {
        ctx.drawLinearGradient(
            borderGrad,
            start: CGPoint(x: winRect.minX, y: winRect.maxY),
            end: CGPoint(x: winRect.maxX, y: winRect.minY),
            options: []
        )
    }
    ctx.restoreGState()

    guard let cgImage = ctx.makeImage() else { return nil }
    let rep = NSBitmapImageRep(cgImage: cgImage)
    return rep.representation(using: .png, properties: [:])
}

let specs: [(name: String, px: Int)] = [
    ("icon_16x16.png", 16),
    ("icon_16x16@2x.png", 32),
    ("icon_32x32.png", 32),
    ("icon_32x32@2x.png", 64),
    ("icon_128x128.png", 128),
    ("icon_128x128@2x.png", 256),
    ("icon_256x256.png", 256),
    ("icon_256x256@2x.png", 512),
    ("icon_512x512.png", 512),
    ("icon_512x512@2x.png", 1024)
]

for spec in specs {
    guard let png = renderIconPNG(pixelSize: spec.px) else {
        fputs("Failed to render \(spec.name)\n", stderr)
        exit(1)
    }
    try png.write(to: tempIconset.appendingPathComponent(spec.name))
}

let outDir = URL(fileURLWithPath: outputICNSPath).deletingLastPathComponent()
try FileManager.default.createDirectory(at: outDir, withIntermediateDirectories: true)

let proc = Process()
proc.executableURL = URL(fileURLWithPath: "/usr/bin/iconutil")
proc.arguments = ["-c", "icns", tempIconset.path, "-o", outputICNSPath]
try proc.run()
proc.waitUntilExit()
exit(proc.terminationStatus)
