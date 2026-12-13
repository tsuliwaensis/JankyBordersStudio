// SPDX-License-Identifier: GPL-3.0-only
//
// Copyright (C) 2026 RHPT.
//
// This file is part of JankyBorders Studio, a front-end and fork of
// JankyBorders, and is licensed under the GNU General Public License v3.0.
// This program comes with ABSOLUTELY NO WARRANTY; see LICENSE for details.

import Foundation
import ServiceManagement

struct StudioError: LocalizedError {
    let message: String
    init(_ message: String) { self.message = message }
    var errorDescription: String? { message }
}

struct CommandOutput {
    let status: Int32
    let text: String

    nonisolated static func run(_ path: String, _ arguments: [String]) throws -> Self {
        let process = Process()
        let pipe = Pipe()
        process.executableURL = URL(fileURLWithPath: path)
        process.arguments = arguments
        process.standardInput = FileHandle.nullDevice
        process.standardOutput = pipe
        process.standardError = pipe
        try process.run()
        let data = pipe.fileHandleForReading.readDataToEndOfFile()
        process.waitUntilExit()
        return Self(status: process.terminationStatus, text: String(decoding: data, as: UTF8.self))
    }

    nonisolated static func runAsync(_ path: String, _ arguments: [String]) async throws -> Self {
        try await withCheckedThrowingContinuation { continuation in
            DispatchQueue.global(qos: .userInitiated).async {
                do {
                    continuation.resume(returning: try run(path, arguments))
                } catch {
                    continuation.resume(throwing: error)
                }
            }
        }
    }

    @discardableResult
    nonisolated func checked(_ operation: String) throws -> String {
        guard status == 0 else {
            throw StudioError("\(operation) failed (\(status)). \(text.trimmingCharacters(in: .whitespacesAndNewlines))")
        }
        return text
    }
}

struct LoginAgentMigration {
    let legacy: URL
    let recovery: URL

    private struct Record: Codable {
        let plist: Data
        let wasLoaded: Bool
    }

    /// The journal is outside LaunchAgents so launchd cannot load both copies.
    func enable(status: () -> SMAppService.Status, loaded: () async throws -> Bool,
                unload: () async throws -> Void, load: () async throws -> Void,
                register: () throws -> Void) async throws {
        let fm = FileManager.default
        let decoder = PropertyListDecoder()
        var record: Record?
        if fm.fileExists(atPath: recovery.path) {
            record = try decoder.decode(Record.self, from: Data(contentsOf: recovery))
        } else if fm.fileExists(atPath: legacy.path) {
            let previous = try Record(plist: Data(contentsOf: legacy), wasLoaded: try await loaded())
            try fm.createDirectory(at: recovery.deletingLastPathComponent(), withIntermediateDirectories: true)
            try PropertyListEncoder().encode(previous).write(to: recovery, options: .atomic)
            record = previous
        }

        if let record, fm.fileExists(atPath: legacy.path) {
            func verifyOriginal() throws {
                guard try Data(contentsOf: legacy) == record.plist else {
                    throw StudioError("The legacy login item changed during migration. Its backup is at \(recovery.path).")
                }
            }
            try verifyOriginal()
            // The old file and v2 use different labels. Even an already
            // enabled replacement cannot unload the file-backed job for us.
            if try await loaded() { try await unload() }
            // Either launchctl call may have suspended while the user edited the file.
            try verifyOriginal()
            try fm.removeItem(at: legacy)
        }
        do {
            if status() != .enabled && status() != .requiresApproval { try register() }
            switch status() {
            case .enabled: break
            case .requiresApproval: return
            default: throw StudioError("macOS did not register the bundled login item.")
            }
        } catch {
            if let record {
                try record.plist.write(to: legacy, options: .withoutOverwriting)
                if record.wasLoaded, try !(await loaded()) { try await load() }
                try fm.removeItem(at: recovery)
            }
            throw error
        }
        if record != nil { try fm.removeItem(at: recovery) }
    }
}

struct BundledAgentStatus: Equatable {
    let current: SMAppService.Status
    let legacy: SMAppService.Status

    var enabledLabel: String? {
        if current == .enabled { return BordersAppStore.daemonAgentLabel }
        if legacy == .enabled { return BordersAppStore.legacyDaemonAgentLabel }
        return nil
    }

    var requiresApproval: Bool {
        current == .requiresApproval || (current != .enabled && legacy == .requiresApproval)
    }

    // A pending replacement can coexist with a working older agent.
    func launchLabel() throws -> String? {
        if enabledLabel == nil && requiresApproval {
            throw StudioError("Approve the login item before starting it.")
        }
        return enabledLabel
    }

    var shouldMigrate: Bool {
        guard current != .requiresApproval else { return false }
        // Do not use a new label to reactivate an unapproved login item.
        return legacy == .enabled || (legacy == .requiresApproval && current == .enabled)
    }
}

struct BundledAgentMigration {
    // The old registration stays in place until the replacement is enabled.
    static func migrate(oldStatus: () -> SMAppService.Status,
                        newStatus: () -> SMAppService.Status,
                        register: () throws -> Void,
                        unregisterOld: () async throws -> Void) async throws -> Bool {
        let status = BundledAgentStatus(current: newStatus(), legacy: oldStatus())
        guard status.shouldMigrate else { return false }
        if status.current != .enabled { try register() }
        switch newStatus() {
        case .enabled:
            try await unregisterOld()
            return true
        case .requiresApproval:
            return false
        default:
            throw StudioError("macOS did not register the replacement login item.")
        }
    }
}
