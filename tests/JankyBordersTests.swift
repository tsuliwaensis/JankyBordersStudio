// SPDX-License-Identifier: GPL-3.0-only
//
// Copyright (C) 2026 RHPT.
//
// This file is part of JankyBorders Studio, a front-end and fork of
// JankyBorders, and is licensed under the GNU General Public License v3.0.
// This program comes with ABSOLUTELY NO WARRANTY; see LICENSE for details.

import XCTest
import ServiceManagement
@testable import JankyBordersStudio

final class JankyBordersTests: XCTestCase {
    func testBundledAgentMigrationKeepsOldUntilReplacementEnabled() async throws {
        var old: SMAppService.Status = .enabled
        var new: SMAppService.Status = .notFound
        var registrations = 0
        var removals = 0
        func migrate() async throws -> Bool {
            try await BundledAgentMigration.migrate(
                oldStatus: { old }, newStatus: { new },
                register: {
                    registrations += 1
                    new = .requiresApproval
                },
                unregisterOld: {
                    removals += 1
                    old = .notRegistered
                })
        }

        let pending = try await migrate()
        XCTAssertFalse(pending)
        XCTAssertEqual(old, .enabled)
        XCTAssertEqual(registrations, 1)
        XCTAssertEqual(removals, 0)
        new = .enabled
        let migrated = try await migrate()
        XCTAssertTrue(migrated)
        XCTAssertEqual(old, .notRegistered)
        XCTAssertEqual(registrations, 1)
        XCTAssertEqual(removals, 1)
        let repeated = try await migrate()
        XCTAssertFalse(repeated)
        XCTAssertEqual(removals, 1)
    }

    func testBundledAgentMigrationPreservesOldOnRegistrationFailure() async {
        var removed = false
        do {
            _ = try await BundledAgentMigration.migrate(
                oldStatus: { .enabled }, newStatus: { .notRegistered },
                register: { throw StudioError("registration failed") },
                unregisterOld: { removed = true })
            XCTFail("Expected registration failure")
        } catch {
            XCTAssertEqual(error.localizedDescription, "registration failed")
        }
        XCTAssertFalse(removed)
    }

    func testBundledAgentMigrationLeavesDisabledRegistrationAlone() async throws {
        var registered = false
        let migrated = try await BundledAgentMigration.migrate(
            oldStatus: { .notRegistered }, newStatus: { .notFound },
            register: { registered = true },
            unregisterOld: { XCTFail("Disabled item should not be removed") })
        XCTAssertFalse(migrated)
        XCTAssertFalse(registered)
    }

    func testBundledAgentMigrationRetriesFailedOldRemoval() async throws {
        var old: SMAppService.Status = .enabled
        var attempts = 0
        func migrate() async throws -> Bool {
            try await BundledAgentMigration.migrate(
                oldStatus: { old }, newStatus: { .enabled },
                register: { XCTFail("Replacement is already enabled") },
                unregisterOld: {
                    attempts += 1
                    if attempts == 1 { throw StudioError("unregister failed") }
                    old = .notRegistered
                })
        }
        do {
            _ = try await migrate()
            XCTFail("Expected unregistration failure")
        } catch {
            XCTAssertEqual(error.localizedDescription, "unregister failed")
        }
        XCTAssertEqual(old, .enabled)
        let migrated = try await migrate()
        XCTAssertTrue(migrated)
        XCTAssertEqual(old, .notRegistered)
        XCTAssertEqual(attempts, 2)
    }

    func testBundledAgentLaunchDuringMigration() throws {
        let pending = BundledAgentStatus(current: .requiresApproval, legacy: .enabled)
        XCTAssertTrue(pending.requiresApproval)
        XCTAssertFalse(pending.shouldMigrate)
        XCTAssertEqual(try pending.launchLabel(), BordersAppStore.legacyDaemonAgentLabel)

        let ready = BundledAgentStatus(current: .enabled, legacy: .enabled)
        XCTAssertTrue(ready.shouldMigrate)
        XCTAssertEqual(try ready.launchLabel(), BordersAppStore.daemonAgentLabel)

        XCTAssertThrowsError(try BundledAgentStatus(current: .requiresApproval, legacy: .notRegistered).launchLabel())
        XCTAssertNil(try BundledAgentStatus(current: .notRegistered, legacy: .notRegistered).launchLabel())
    }

    func testUnapprovedLegacyAgentDoesNotRegisterReplacement() async throws {
        let migrated = try await BundledAgentMigration.migrate(
            oldStatus: { .requiresApproval }, newStatus: { .notRegistered },
            register: { XCTFail("Do not bypass the previous approval decision") },
            unregisterOld: { XCTFail("Keep the previous registration") })
        XCTAssertFalse(migrated)
    }

    func testLaunchAgentFailureDetection() {
        let config = "state = spawn scheduled\n\tlast exit code = 78: EX_CONFIG\n"
        let signing = "last exit reason = OS_REASON_CODESIGNING\n"
        XCTAssertEqual(BordersAppStore.agentLaunchFailure(config), "configuration")
        XCTAssertEqual(BordersAppStore.agentLaunchFailure(signing), "signing")
        XCTAssertEqual(BordersAppStore.agentLaunchFailure(config + signing), "signing")
        XCTAssertNil(BordersAppStore.agentLaunchFailure("state = waiting\n\tlast exit code = 0\n"))
        XCTAssertNil(BordersAppStore.agentLaunchFailure("last exit code = 178: EX_CONFIG\n"))
    }

    func testARGBColorParsingAndHexFormatting() {
        let parsed = ARGBColor.parse("0xffcba6f7")
        XCTAssertNotNil(parsed)
        XCTAssertEqual(parsed?.alpha, 0xFF)
        XCTAssertEqual(parsed?.red, 0xCB)
        XCTAssertEqual(parsed?.green, 0xA6)
        XCTAssertEqual(parsed?.blue, 0xF7)
        XCTAssertEqual(parsed?.hexString, "0xffcba6f7")

        let shortRGB = ARGBColor.parse("#89B4FA")
        XCTAssertEqual(shortRGB?.hexString, "0xff89b4fa")
    }

    func testColorStyleModesAndGlowRoundTrip() {
        let glowGradient = ColorStyleConfig(
            mode: .gradient,
            glow: true,
            gradientDirection: .topLeftToBottomRight,
            gradientStart: ARGBColor(argb: 0xFFCBA6F7),
            gradientEnd: ARGBColor(argb: 0xFF89B4FA)
        )
        let cli = glowGradient.cliValue()
        XCTAssertEqual(cli, "glow(gradient(top_left=0xffcba6f7,bottom_right=0xff89b4fa))")

        let decoded = ColorStyleConfig.parse(cli)
        XCTAssertEqual(decoded?.mode, .gradient)
        XCTAssertEqual(decoded?.glow, true)
        XCTAssertEqual(decoded?.gradientDirection, .topLeftToBottomRight)
        XCTAssertEqual(decoded?.gradientStart.uint32Value, 0xFFCBA6F7)
        XCTAssertEqual(decoded?.gradientEnd.uint32Value, 0xFF89B4FA)

        let fourSides = ColorStyleConfig(
            mode: .fourSide,
            glow: true,
            topColor: ARGBColor(argb: 0xFFFF0000),
            rightColor: ARGBColor(argb: 0xFF00FF00),
            bottomColor: ARGBColor(argb: 0xFF0000FF),
            leftColor: ARGBColor(argb: 0xFFFFFF00)
        )
        let fourCLI = fourSides.cliValue()
        XCTAssertEqual(fourCLI, "glow(0xffff0000,0xff00ff00,0xff0000ff,0xffffff00)")
        let decodedFour = ColorStyleConfig.parse(fourCLI)
        XCTAssertEqual(decodedFour?.mode, .fourSide)
        XCTAssertEqual(decodedFour?.glow, true)
        XCTAssertEqual(decodedFour?.rightColor.uint32Value, 0xFF00FF00)
        XCTAssertEqual(decodedFour?.leftColor.uint32Value, 0xFFFFFF00)
    }

    func testBordersrcRoundTripSerialization() {
        let cfg = BordersConfiguration(
            style: .uniform,
            order: .above,
            width: 6.0,
            gap: 3.25,
            hidpi: true,
            renderer: .layer,
            activeOnly: true,
            axFocus: true,
            fadeDuration: 180,
            activeColor: ColorStyleConfig(mode: .solid, glow: true, solidColor: ARGBColor(argb: 0xFFC59353)),
            inactiveColor: ColorStyleConfig(
                mode: .twoSide,
                glow: false,
                topColor: ARGBColor(argb: 0xFF112233),
                bottomColor: ARGBColor(argb: 0xFF445566)
            ),
            backgroundEnabled: true,
            backgroundColor: ColorStyleConfig(mode: .solid, glow: false, solidColor: ARGBColor(argb: 0x22000000)),
            blacklist: ["Finder", "System Settings"],
            whitelist: ["Ghostty"]
        )

        let rc = cfg.bordersrcContent(preferredBinaryPath: "/Applications/JankyBorders Studio.app/Contents/MacOS/borders")
        let parsed = BordersConfiguration.parseBordersrc(rc)
        XCTAssertNotNil(parsed)
        XCTAssertEqual(parsed?.style, .uniform)
        XCTAssertEqual(parsed?.order, .above)
        XCTAssertEqual(parsed?.width, 6.0)
        XCTAssertEqual(parsed?.gap, 3.25)
        XCTAssertEqual(parsed?.hidpi, true)
        XCTAssertEqual(parsed?.renderer, .layer)
        XCTAssertEqual(parsed?.activeOnly, true)
        XCTAssertEqual(parsed?.axFocus, true)
        XCTAssertEqual(parsed?.fadeDuration, 180)
        XCTAssertEqual(parsed?.activeColor.cliValue(), "glow(0xffc59353)")
        XCTAssertEqual(parsed?.inactiveColor.cliValue(), "0xff112233,0xff445566")
        XCTAssertEqual(parsed?.backgroundEnabled, true)
        XCTAssertEqual(parsed?.blacklist, ["Finder", "System Settings"])
        XCTAssertEqual(parsed?.whitelist, ["Ghostty"])
    }

    func testPauseAndAutomaticPlacementRoundTrip() throws {
        let legacy = try JSONDecoder().decode(BordersConfiguration.self, from: Data("{}".utf8))
        XCTAssertFalse(legacy.paused)
        XCTAssertEqual(legacy.position, .outside)
        var config = BordersConfiguration(style: .square, gap: 3)
        config.paused = true
        config.position = .automatic
        let saved = try JSONEncoder().encode(config)
        XCTAssertEqual(try JSONDecoder().decode(BordersConfiguration.self, from: saved), config)
        var imported = try XCTUnwrap(BordersConfiguration.parseBordersrc(config.bordersrcContent()))
        XCTAssertTrue(imported.paused)
        XCTAssertEqual(imported.position, .automatic)
        XCTAssertEqual(imported.style, .square)
        imported.paused = false
        imported.position = .outside
        XCTAssertTrue(imported.cliArguments().contains("style=square"))
        XCTAssertTrue(imported.cliArguments().contains("position=default"))
        XCTAssertFalse(imported.cliArguments().contains("style=none"))
        XCTAssertNil(BordersConfiguration.parseBordersrc("style=rounded order=apple width=nan"))
    }

    func testPlacementMigrationAndAliases() throws {
        for (flag, expected) in [(true, BorderPositionOption.automatic), (false, .outside)] {
            let data = Data(#"{"autoPosition":\#(flag)}"#.utf8)
            XCTAssertEqual(try JSONDecoder().decode(BordersConfiguration.self, from: data).position, expected)
        }
        for alias in ["outside", "default"] {
            XCTAssertEqual(BordersConfiguration.parseBordersrc("position=\(alias)")?.position, .outside)
        }
        XCTAssertNil(BordersConfiguration.parseBordersrc("position=center"))
        XCTAssertEqual(BorderPositionOption.allCases.map(\.title), ["Outside", "Inside", "Automatic"])
    }

    func testInsidePreservesPreferredSettings() throws {
        var config = BordersConfiguration(position: .inside, gap: 3.5, renderer: .layer, activeOnly: true)
        config.backgroundEnabled = true
        XCTAssertEqual(config.effectiveOrder, .above)
        XCTAssertFalse(config.layerRendererEffective)
        XCTAssertTrue(config.cliArguments().contains("position=inside"))
        XCTAssertTrue(config.cliArguments().contains("order=below"))
        let saved = try JSONEncoder().encode(config)
        XCTAssertEqual(try JSONDecoder().decode(BordersConfiguration.self, from: saved), config)
        var imported = try XCTUnwrap(BordersConfiguration.parseBordersrc(config.bordersrcContent()))
        XCTAssertEqual(imported.position, .inside)
        XCTAssertEqual(imported.gap, 3.5)
        XCTAssertTrue(imported.backgroundEnabled)
        imported.position = .outside
        XCTAssertEqual(imported.effectiveOrder, .below)
        XCTAssertTrue(imported.layerRendererEffective)
    }

    func testGapDefaultsAndPersistence() throws {
        let old = try JSONDecoder().decode(BordersConfiguration.self, from: Data("{}".utf8))
        XCTAssertEqual(old.gap, 0)
        XCTAssertTrue(old.cliArguments().contains("gap=0.0"))
        XCTAssertEqual(BordersConfiguration.parseBordersrc("width=4")?.gap, 0)
        XCTAssertEqual(BordersConfiguration.parseBordersrc("gap=-5")?.gap, 0)
        XCTAssertNil(BordersConfiguration.parseBordersrc("gap=NaN gap=inf gap=3pt"))
        let config = try XCTUnwrap(BordersConfiguration.parseBordersrc("gap=3.25"))
        XCTAssertTrue(config.cliArguments().contains("gap=3.25"))
        let saved = try JSONEncoder().encode(config)
        XCTAssertEqual(try JSONDecoder().decode(BordersConfiguration.self, from: saved).gap, 3.25)
    }

    func testWindowGapCanOverrideWithZeroOrInherit() throws {
        var pin = WindowOverrideConfig(wid: 12, appName: "Test", windowTitle: "",
            overrideActiveColor: false, activeColor: ColorStyleConfig(), inactiveColor: ColorStyleConfig(),
            overrideWidth: false, width: 5, overrideStyle: false, style: .round, overrideOrder: false, order: .below)
        let inherited = try JSONEncoder().encode(pin)
        XCTAssertEqual(try JSONDecoder().decode(WindowOverrideConfig.self, from: inherited).cliArguments(), ["apply-to=12"])
        pin.gap = 0
        let saved = try JSONEncoder().encode(pin)
        XCTAssertEqual(try JSONDecoder().decode(WindowOverrideConfig.self, from: saved).cliArguments(), ["apply-to=12", "gap=0.0"])
        pin.gap = 2.5
        XCTAssertEqual(pin.cliArguments(), ["apply-to=12", "gap=2.5"])
    }

    func testLayerRendererOnlyEffectiveWithInvisibleInactiveBorders() {
        var cfg = BordersConfiguration()
        XCTAssertEqual(cfg.renderer, .cg)
        XCTAssertFalse(cfg.layerRendererEffective)

        cfg.renderer = .layer
        cfg.inactiveColor = ColorStyleConfig(mode: .solid, glow: false, solidColor: ARGBColor(argb: 0x44414550))
        XCTAssertFalse(cfg.layerRendererEffective)

        cfg.inactiveColor = ColorStyleConfig(mode: .solid, glow: true, solidColor: .transparent)
        XCTAssertTrue(cfg.layerRendererEffective)

        cfg.backgroundEnabled = true
        cfg.order = .below
        cfg.backgroundColor = ColorStyleConfig(mode: .solid, glow: false, solidColor: ARGBColor(argb: 0x22000000))
        XCTAssertFalse(cfg.layerRendererEffective)

        cfg.inactiveColor = ColorStyleConfig(mode: .solid, glow: false, solidColor: ARGBColor(argb: 0xff414550))
        cfg.activeOnly = true
        XCTAssertTrue(cfg.layerRendererEffective)
    }

    func testDisableInactiveBordersToggleAndLegacyJSONDecoding() throws {
        // 1. Disabling inactive borders preserves inactiveColor while emitting 0x00000000 and enabling layer
        var cfg = BordersConfiguration(
            renderer: .layer,
            inactiveBordersEnabled: false,
            inactiveColor: ColorStyleConfig(mode: .solid, glow: false, solidColor: ARGBColor(argb: 0x88334455))
        )
        XCTAssertEqual(cfg.inactiveColor.solidColor.uint32Value, 0x88334455)
        XCTAssertTrue(cfg.effectiveInactiveColor.isInvisible)
        XCTAssertTrue(cfg.layerRendererEffective)
        XCTAssertTrue(cfg.cliArguments().contains("inactive_color=0x00000000"))

        // Round-trip bordersrc preserves inactiveBordersEnabled == false
        let rcOff = cfg.bordersrcContent(preferredBinaryPath: "/Applications/JankyBorders Studio.app/Contents/MacOS/borders")
        let parsedOff = BordersConfiguration.parseBordersrc(rcOff)
        XCTAssertEqual(parsedOff?.inactiveBordersEnabled, false)
        XCTAssertEqual(parsedOff?.effectiveInactiveColor.isInvisible, true)

        // Turning inactiveBordersEnabled back on emits the saved color
        cfg.inactiveBordersEnabled = true
        XCTAssertFalse(cfg.layerRendererEffective)
        XCTAssertTrue(cfg.cliArguments().contains("inactive_color=0x88334455"))
        let rcOn = cfg.bordersrcContent(preferredBinaryPath: "/Applications/JankyBorders Studio.app/Contents/MacOS/borders")
        let parsedOn = BordersConfiguration.parseBordersrc(rcOn)
        XCTAssertEqual(parsedOn?.inactiveBordersEnabled, true)
        XCTAssertEqual(parsedOn?.inactiveColor.cliValue(), "0x88334455")

        // 2. Decoding legacy JSON without inactiveBordersEnabled infers state without throwing
        let legacyTransparentJSON = """
        {
          "style": "round",
          "order": "above",
          "width": 5.0,
          "hidpi": true,
          "renderer": "layer",
          "activeOnly": false,
          "axFocus": false,
          "fadeDuration": 150.0,
          "activeColor": {
            "mode": "solid",
            "glow": false,
            "solidColor": {"alpha": 255, "red": 255, "green": 255, "blue": 255},
            "topColor": {"alpha": 255, "red": 255, "green": 255, "blue": 255},
            "rightColor": {"alpha": 255, "red": 137, "green": 180, "blue": 250},
            "bottomColor": {"alpha": 255, "red": 148, "green": 226, "blue": 213},
            "leftColor": {"alpha": 255, "red": 249, "green": 226, "blue": 175},
            "gradientDirection": "tl_br",
            "gradientStart": {"alpha": 255, "red": 203, "green": 166, "blue": 247},
            "gradientEnd": {"alpha": 255, "red": 137, "green": 180, "blue": 250}
          },
          "inactiveColor": {
            "mode": "solid",
            "glow": false,
            "solidColor": {"alpha": 0, "red": 65, "green": 69, "blue": 80},
            "topColor": {"alpha": 0, "red": 65, "green": 69, "blue": 80},
            "rightColor": {"alpha": 255, "red": 137, "green": 180, "blue": 250},
            "bottomColor": {"alpha": 255, "red": 148, "green": 226, "blue": 213},
            "leftColor": {"alpha": 255, "red": 249, "green": 226, "blue": 175},
            "gradientDirection": "tl_br",
            "gradientStart": {"alpha": 255, "red": 203, "green": 166, "blue": 247},
            "gradientEnd": {"alpha": 255, "red": 137, "green": 180, "blue": 250}
          },
          "backgroundEnabled": false,
          "backgroundColor": {
            "mode": "solid",
            "glow": false,
            "solidColor": {"alpha": 34, "red": 0, "green": 0, "blue": 0},
            "topColor": {"alpha": 34, "red": 0, "green": 0, "blue": 0},
            "rightColor": {"alpha": 255, "red": 137, "green": 180, "blue": 250},
            "bottomColor": {"alpha": 255, "red": 148, "green": 226, "blue": 213},
            "leftColor": {"alpha": 255, "red": 249, "green": 226, "blue": 175},
            "gradientDirection": "tl_br",
            "gradientStart": {"alpha": 255, "red": 203, "green": 166, "blue": 247},
            "gradientEnd": {"alpha": 255, "red": 137, "green": 180, "blue": 250}
          },
          "blacklist": [],
          "whitelist": []
        }
        """.data(using: .utf8)!

        let decodedLegacy = try JSONDecoder().decode(BordersConfiguration.self, from: legacyTransparentJSON)
        XCTAssertFalse(decodedLegacy.inactiveBordersEnabled)
        XCTAssertTrue(decodedLegacy.inactiveColor.solidColor.alpha > 0)
        XCTAssertEqual(decodedLegacy.inactiveColor.solidColor.red, 65)
    }

    func testCDaemonParserAndInterpolationSuite() throws {
        let productsDir = Bundle.main.bundleURL.deletingLastPathComponent()
        let cTestBinary = productsDir.appendingPathComponent("ColorStyleTests")
        XCTAssertTrue(FileManager.default.isExecutableFile(atPath: cTestBinary.path), "Expected ColorStyleTests binary at \(cTestBinary.path)")

        let proc = Process()
        proc.executableURL = cTestBinary
        let outPipe = Pipe()
        proc.standardOutput = outPipe
        proc.standardError = outPipe
        try proc.run()
        proc.waitUntilExit()

        let output = String(data: outPipe.fileHandleForReading.readDataToEndOfFile(), encoding: .utf8) ?? ""
        XCTAssertEqual(proc.terminationStatus, 0, "C test suite failed:\n\(output)")
        XCTAssertTrue(output.contains("ok"), "Unexpected C test output:\n\(output)")
    }

    func testBundledDaemonPathDetectionAndPIDFormatting() {
        XCTAssertTrue(
            BordersAppStore.isBundledBordersExecutablePath(
                Bundle.main.bundleURL.appendingPathComponent("Contents/MacOS/borders").path,
                expectedBundledPath: "/opt/other/borders"
            )
        )
        XCTAssertFalse(
            BordersAppStore.isBundledBordersExecutablePath(
                "/opt/homebrew/opt/borders/bin/borders",
                expectedBundledPath: "/Applications/JankyBorders Studio.app/Contents/MacOS/borders"
            )
        )
        XCTAssertEqual(
            DaemonRunState.runningBundled(
                pid: 37248,
                path: "/Applications/JankyBorders Studio.app/Contents/MacOS/borders"
            ).statusLabel,
            "Running (PID 37248)"
        )
        XCTAssertEqual(
            DaemonRunState.runningExternal(
                pid: 37248,
                path: "/opt/homebrew/bin/borders",
                isHomebrewService: true
            ).statusLabel,
            "External Homebrew Daemon (PID 37248)"
        )
    }

    @MainActor
    func testBothBundledAgentDefinitionsLaunchTheEmbeddedEngine() throws {
        let bundle = Bundle.main.bundleURL
        let directory = bundle.appendingPathComponent("Contents/Library/LaunchAgents")
        for (name, label) in [(BordersAppStore.daemonAgentPlistName, BordersAppStore.daemonAgentLabel),
                              (BordersAppStore.legacyDaemonAgentPlistName, BordersAppStore.legacyDaemonAgentLabel)] {
            let data = try Data(contentsOf: directory.appendingPathComponent(name))
            let plist = try XCTUnwrap(PropertyListSerialization.propertyList(from: data, format: nil) as? [String: Any])
            XCTAssertEqual(plist["Label"] as? String, label)
            XCTAssertEqual(plist["AssociatedBundleIdentifiers"] as? [String], [BordersAppStore.appBundleIdentifier])
            let program = try XCTUnwrap(plist["BundleProgram"] as? String)
            XCTAssertEqual(program, "Contents/MacOS/borders")
            XCTAssertTrue(FileManager.default.isExecutableFile(atPath: bundle.appendingPathComponent(program).path))
        }
    }

    func testBundledLicenseResourcePresent() throws {
        let url = Bundle.main.url(forResource: "LICENSE", withExtension: nil)
        XCTAssertNotNil(url, "Expected LICENSE to be bundled in app resources")
        let contents = try String(contentsOf: try XCTUnwrap(url), encoding: .utf8)
        XCTAssertTrue(contents.contains("GNU GENERAL PUBLIC LICENSE"))
    }

    @MainActor
    func testHelpWindowsExcludedFromWindowsMenu() {
        let aboutWindow = HelpWindowController.makeAboutWindow()
        XCTAssertTrue(aboutWindow.isExcludedFromWindowsMenu)
        let licenseWindow = HelpWindowController.makeLicenseWindow()
        XCTAssertTrue(licenseWindow.isExcludedFromWindowsMenu)
        let mergedWindow = HelpWindowController.makeMergedPullRequestsWindow()
        XCTAssertTrue(mergedWindow.isExcludedFromWindowsMenu)
        XCTAssertEqual(mergedWindow.title, "PRs Merged")
    }

    func testMergedPullRequestsHaveDistinctLinks() {
        let requests = MergedPullRequest.all
        XCTAssertEqual(requests.map(\.number), [191, 195, 196, 203, 204, 205, 206, 208, 210, 211, 212, 215, 216, 217, 219])
        for request in requests {
            XCTAssertFalse(request.title.isEmpty)
            XCTAssertEqual(request.url.absoluteString, "https://github.com/FelixKratz/JankyBorders/pull/\(request.number)")
        }
    }

    func testProcessStartTimeLookupForCurrentProcess() {
        XCTAssertNotNil(BordersAppStore.processStartTime(forPID: getpid()))
    }
}

final class ProjectReviewRegressionTests: XCTestCase {
    private func temporaryHome() throws -> URL {
        let url = FileManager.default.temporaryDirectory.appendingPathComponent(UUID().uuidString)
        try FileManager.default.createDirectory(at: url, withIntermediateDirectories: true)
        addTeardownBlock { try FileManager.default.removeItem(at: url) }
        return url
    }

    func testPIDCountIncludesLateEntriesAndClampsToCapacity() {
        let pids = Array(Int32(1)...Int32(100))
        XCTAssertTrue(BordersAppStore.listedPIDs(pids, returned: 100).contains(90))
        XCTAssertEqual(BordersAppStore.listedPIDs(pids, returned: 140).count, 100)
        XCTAssertTrue(BordersAppStore.listedPIDs(pids, returned: -1).isEmpty)
        XCTAssertFalse(BordersAppStore.isBundledBordersExecutablePath("/tmp/JankyBorders/debug", expectedBundledPath: "/app/borders"))
        XCTAssertFalse(BordersAppStore.isBundledBordersExecutablePath("/tmp/JankyBorders/borders", expectedBundledPath: "/app/borders"))
    }

    func testBothConfigLocationsRequireExplicitAdoption() throws {
        for isFallback in [false, true] {
            let file = try BordersrcFile(home: temporaryHome())
            let source = isFallback ? file.fallback : file.primary
            let fm = FileManager.default
            try fm.createDirectory(at: source.deletingLastPathComponent(), withIntermediateDirectories: true)
            let original = Data("#!/bin/sh\n# my settings\nwidth=4\n".utf8)
            try original.write(to: source)
            let generated = BordersConfiguration().bordersrcContent()
            XCTAssertEqual(try file.write(generated), source)
            XCTAssertEqual(try Data(contentsOf: source), original)
            if isFallback { XCTAssertFalse(fm.fileExists(atPath: file.primary.path)) }
            XCTAssertNil(try file.write(generated, replacing: source))
            XCTAssertNil(try file.write(generated))
            let backups = try fm.contentsOfDirectory(at: source.deletingLastPathComponent(), includingPropertiesForKeys: nil)
                .filter { $0.lastPathComponent.hasPrefix(source.lastPathComponent + ".backup-") }
            XCTAssertEqual(backups.count, 1)
            XCTAssertEqual(try Data(contentsOf: XCTUnwrap(backups.first)), original)
            XCTAssertEqual(try String(contentsOf: file.primary, encoding: .utf8), generated)
        }
    }

    func testLiteralArgumentsMatchBashAndImporter() throws {
        let dir = try temporaryHome()
        let recorder = dir.appendingPathComponent("record arguments")
        let script = "#!/bin/bash\nprintf '%s\\0' \"$@\"\n"
        try script.write(to: recorder, atomically: true, encoding: .utf8)
        try FileManager.default.setAttributes([.posixPermissions: 0o700], ofItemAtPath: recorder.path)
        var config = BordersConfiguration()
        config.blacklist = ["A B", "O'Brien", "Back\\slash", "a\u{60}b", "Line one\n# line two", "a)"]
        let generated = config.bordersrcContent(preferredBinaryPath: recorder.path)
        XCTAssertEqual(BordersConfiguration.parseBordersrc(generated)?.blacklist, config.blacklist)
        let expected = config.cliArguments().joined(separator: "\0") + "\0"
        for command in [generated, config.shellCommand(binaryPath: recorder.path)] {
            let output = try CommandOutput.run("/bin/bash", ["-c", command])
            XCTAssertEqual(output.status, 0)
            XCTAssertEqual(output.text, expected)
        }
        config.whitelist = ["An,App"]
        XCTAssertThrowsError(try config.validateFilters())
    }

    func testBundleSelectionKeepsSharedLaunchersDistinct() throws {
        XCTAssertEqual(BordersAppStore.appFilterName(URL(fileURLWithPath: "/Applications/One.app")), "One.app")
        XCTAssertEqual(BordersAppStore.appFilterName(URL(fileURLWithPath: "/Applications/Two.app")), "Two.app")
        XCTAssertNil(BordersAppStore.appFilterName(URL(fileURLWithPath: "/tmp/file.txt")))

        let root = try temporaryHome()
        for (name, identifier) in [("First.app", "com.example.one"), ("Second.app", "com.example.two")] {
            let contents = root.appendingPathComponent(name).appendingPathComponent("Contents")
            try FileManager.default.createDirectory(at: contents, withIntermediateDirectories: true)
            let plist: [String: Any] = [
                "CFBundleExecutable": "Electron",
                "CFBundleIdentifier": identifier
            ]
            let data = try PropertyListSerialization.data(fromPropertyList: plist, format: .xml, options: 0)
            try data.write(to: contents.appendingPathComponent("Info.plist"))
        }

        XCTAssertEqual(
            BordersAppStore.appFilterName(root.appendingPathComponent("First.app")),
            "bundle:com.example.one"
        )
        XCTAssertEqual(
            BordersAppStore.appFilterName(root.appendingPathComponent("Second.app")),
            "bundle:com.example.two"
        )
    }

    func testLoginMigrationRecoveryAndPendingApproval() async throws {
        for initialLoad in [true, false] {
            let root = try temporaryHome()
            let legacy = root.appendingPathComponent("legacy.plist")
            let recovery = root.appendingPathComponent("recovery.plist")
            let migration = LoginAgentMigration(legacy: legacy, recovery: recovery)
            let original = Data("original launch configuration".utf8)
            try original.write(to: legacy)
            var loaded = initialLoad
            var status: SMAppService.Status = .notRegistered
            var failUnload = initialLoad
            var failRegister = true
            var registrations = 0
            func enable() async throws {
                try await migration.enable(status: { status }, loaded: { loaded }, unload: {
                    if failUnload { throw StudioError("unload failed") }
                    loaded = false
                }, load: { loaded = true }, register: {
                    registrations += 1
                    if failRegister { throw StudioError("registration failed") }
                    status = .requiresApproval
                })
            }
            if initialLoad {
                do {
                    try await enable()
                    XCTFail("Expected unload to fail")
                } catch let error as StudioError {
                    XCTAssertEqual(error.message, "unload failed")
                }
                XCTAssertEqual(registrations, 0)
                XCTAssertTrue(loaded)
                XCTAssertEqual(try Data(contentsOf: legacy), original)
            }
            failUnload = false
            do {
                try await enable()
                XCTFail("Expected registration to fail")
            } catch let error as StudioError {
                XCTAssertEqual(error.message, "registration failed")
            }
            XCTAssertEqual(loaded, initialLoad)
            XCTAssertEqual(try Data(contentsOf: legacy), original)
            failRegister = false
            try await enable()
            XCTAssertFalse(loaded)
            XCTAssertTrue(FileManager.default.fileExists(atPath: recovery.path))
            XCTAssertFalse(FileManager.default.fileExists(atPath: legacy.path))
            try await enable() // Re-entry after Studio exits while approval is pending.
            XCTAssertEqual(registrations, 2)
            status = .enabled
            try await enable()
            XCTAssertFalse(FileManager.default.fileExists(atPath: recovery.path))
        }
    }

    func testMigrationPreservesAnEditDuringUnload() async throws {
        let root = try temporaryHome()
        let legacy = root.appendingPathComponent("legacy.plist")
        let recovery = root.appendingPathComponent("recovery.plist")
        let edited = Data("changed while unloading".utf8)
        try Data("original".utf8).write(to: legacy)
        do {
            try await LoginAgentMigration(legacy: legacy, recovery: recovery).enable(
                status: { .notRegistered }, loaded: { true }, unload: { try edited.write(to: legacy) },
                load: { XCTFail("Do not load an edited file") }, register: { XCTFail("Expected migration to stop") })
            XCTFail("Expected a conflict")
        } catch let error as StudioError {
            XCTAssertTrue(error.message.contains(recovery.path))
        }
        XCTAssertEqual(try Data(contentsOf: legacy), edited)
        XCTAssertTrue(FileManager.default.fileExists(atPath: recovery.path))
    }

    func testMigrationUnloadsLegacyFileWhenReplacementAlreadyRegistered() async throws {
        for status in [SMAppService.Status.enabled, .requiresApproval] {
            let root = try temporaryHome()
            let legacy = root.appendingPathComponent("legacy.plist")
            let recovery = root.appendingPathComponent("recovery.plist")
            try Data("original".utf8).write(to: legacy)
            var loaded = true
            try await LoginAgentMigration(legacy: legacy, recovery: recovery).enable(
                status: { status }, loaded: { loaded }, unload: { loaded = false },
                load: { XCTFail("Unexpected rollback") }, register: { XCTFail("Already registered") })
            XCTAssertFalse(loaded)
            XCTAssertFalse(FileManager.default.fileExists(atPath: legacy.path))
            XCTAssertEqual(FileManager.default.fileExists(atPath: recovery.path), status == .requiresApproval)
        }
    }

    func testLoginMigrationWithTemporaryLaunchctlJob() async throws {
        let folder = try temporaryHome()
        let label = "com.rhpt.JankyBordersStudio.review-test." + UUID().uuidString
        let domain = "gui/\(getuid())"
        let job = "\(domain)/\(label)"
        let original = folder.appendingPathComponent("legacy.plist")
        let replacement = folder.appendingPathComponent("replacement.plist")
        let recovery = folder.appendingPathComponent("recovery.plist")
        let propertyList: [String: Any] = [
            "Label": label,
            "ProgramArguments": ["/bin/sleep", "60"],
            "RunAtLoad": true
        ]
        let data = try PropertyListSerialization.data(fromPropertyList: propertyList, format: .xml, options: 0)
        try data.write(to: original)
        try data.write(to: replacement)

        func ctl(_ args: [String]) async throws {
            _ = try await CommandOutput.runAsync("/bin/launchctl", args).checked(args[0])
        }
        func loaded() async throws -> Bool {
            let result = try await CommandOutput.runAsync("/bin/launchctl", ["print", job])
            if result.status != 0 && result.text.contains("Could not find service") { return false }
            _ = try result.checked("inspect")
            return true
        }

        try await ctl(["bootstrap", domain, original.path])
        defer { _ = try? CommandOutput.run("/bin/launchctl", ["bootout", job]) }

        let migration = LoginAgentMigration(legacy: original, recovery: recovery)
        var state = SMAppService.Status.notRegistered
        func migrate(_ register: () throws -> Void) async throws {
            try await migration.enable(
                status: { state },
                loaded: loaded,
                unload: { try await ctl(["bootout", job]) },
                load: { try await ctl(["bootstrap", domain, original.path]) },
                register: register
            )
        }

        do {
            try await migrate { throw StudioError("expected failure") }
            XCTFail("Expected registration failure to throw")
        } catch let err as StudioError where err.message == "expected failure" {
        }

        let stillLoaded = try await loaded()
        XCTAssertTrue(stillLoaded)
        XCTAssertEqual(try Data(contentsOf: original), data)

        var bootstrapError: Error?
        try await migrate {
            do {
                _ = try CommandOutput.run("/bin/launchctl", ["bootstrap", domain, replacement.path]).checked("bootstrap")
                state = .enabled
            } catch {
                bootstrapError = error
                throw error
            }
        }
        if let bootstrapError { throw bootstrapError }
        let replacedLoaded = try await loaded()
        XCTAssertTrue(replacedLoaded)
        XCTAssertFalse(FileManager.default.fileExists(atPath: recovery.path))
        XCTAssertFalse(FileManager.default.fileExists(atPath: original.path))
    }
}
