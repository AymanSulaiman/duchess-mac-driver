// Installs (or with --uninstall, removes) the Duchess driver extension.
// macOS only activates driver extensions from an app in /Applications.
import Foundation
import SystemExtensions

let driverID = "com.aymansulaiman.DuchessInstaller.DuchessDriver"

final class Delegate: NSObject, OSSystemExtensionRequestDelegate {
    func request(_ request: OSSystemExtensionRequest,
                 actionForReplacingExtension existing: OSSystemExtensionProperties,
                 withExtension ext: OSSystemExtensionProperties) -> OSSystemExtensionRequest.ReplacementAction {
        print("Replacing driver \(existing.bundleShortVersion) with \(ext.bundleShortVersion)")
        return .replace
    }

    func requestNeedsUserApproval(_ request: OSSystemExtensionRequest) {
        print("Approve it in System Settings > General > Login Items & Extensions > Driver Extensions.")
    }

    func request(_ request: OSSystemExtensionRequest, didFinishWithResult result: OSSystemExtensionRequest.Result) {
        print(result == .completed ? "Done." : "Done; takes effect after a restart.")
        exit(0)
    }

    func request(_ request: OSSystemExtensionRequest, didFailWithError error: Error) {
        print("Failed: \(error.localizedDescription)")
        exit(1)
    }
}

let uninstall = CommandLine.arguments.contains("--uninstall")
let request = uninstall
    ? OSSystemExtensionRequest.deactivationRequest(forExtensionWithIdentifier: driverID, queue: .main)
    : OSSystemExtensionRequest.activationRequest(forExtensionWithIdentifier: driverID, queue: .main)
let delegate = Delegate()
request.delegate = delegate
OSSystemExtensionManager.shared.submitRequest(request)
print(uninstall ? "Removing driver..." : "Installing driver...")
RunLoop.main.run()
