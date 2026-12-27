import QtQuick

// Fixed answers for PackManager, UploadManager and DataController so QML pages can be shown
// without the app. Only what the pages under test use. Item root so nested QtObjects are allowed.
Item {
    id: root
    width: 0
    height: 0
    property alias packManager: packManagerObj
    property alias uploadManager: uploadManagerObj
    property alias dataController: dataControllerObj
    property alias settingsManager: settingsManagerObj
    property alias appLanguage: appLanguageObj

    QtObject {
        id: appLanguageObj
        property string choice: ""
        readonly property var languages: [{ code: "en", name: "English" }, { code: "uk", name: "Українська" }]
        readonly property bool restartNeeded: choice === "uk"
    }

    QtObject {
        id: settingsManagerObj
        property string userName: ""
        property string email: ""
        property string firstName: ""
        property string lastName: ""
        property string userReferralCodeHash: ""
        property bool usePreview: false
        property bool useFlash: false
        property bool loggingEnabled: false
        function setUserName(v) { userName = v }
        function setEmail(v) { email = v }
        function setFirstName(v) { firstName = v }
        function setLastName(v) { lastName = v }
        function setUsePreview(v) { usePreview = v }
        function setUseFlash(v) { useFlash = v }
        function setLoggingEnabled(v) { loggingEnabled = v }
        property int saves: 0
        function saveSettings() { saves += 1 }
        function loadSettings() {}
        function setUserLastLogin(d) {}
        function setUserReferralCodeHash(h) { userReferralCodeHash = h }
    }

    QtObject {
        id: packManagerObj
        property var packs: [
            { id: "builtin", name: "Sample pack 2026.10", version: "", bundled: true },
            { id: "coco", name: "Everyday objects (COCO)", version: "1", bundled: false },
            { id: "robo", name: "Model robo", version: "", bundled: false },
            { id: "flow", name: "My flow", version: "", bundled: false },
            { id: "gcpreg", name: "GCP needs register", version: "", bundled: false }
        ]
        property string activeId: "robo"
        property var active: ({ id: "robo", name: "Model robo", version: "", notice: "" })
        property bool importing: false

        signal importFinished(bool success, string message)
        signal packAdded(string id)
        signal classNamesChanged(string id)
        signal cloudSettingsChanged()
        signal cloudTestFinished(bool success, string message)

        function activate(id) {
            activeId = id
            active = packInfo(id)
            uploadManagerObj.editingPackId = id
            uploadManagerObj.destinationId = uploadManagerObj.packDestinationById[id] || "none"
            uploadManagerObj.roboflowDataset = uploadManagerObj.packDatasetById[id] || ""
            uploadManagerObj.editingPackChanged()
            uploadManagerObj.destinationChanged()
        }
        function importZip(url) {}
        function removePack(id) { return "" }
        function packInfo(id) {
            const names = {
                "builtin": "Sample pack 2026.10 with a long title",
                "coco": "Everyday objects (COCO)",
                "robo": "Model robo",
                "flow": "My flow",
                "gcpreg": "GCP needs register"
            }
            // One pack that runs on the device, the rest on a server
            const info = { id: id, name: names[id] || id }
            if (id !== "coco")
                info.cloud = { host: "serverless.roboflow.com" }
            return info
        }
        function classNamesText(id) { return "16 = helmet\n17 = vest" }
        function setClassNames(id, text) { return "" }
        property var classListHook: null
        function classList(id) {
            if (classListHook)
                return classListHook(id)
            // Enough chips to force a vertical scrollbar so layout can reserve its strip.
            return [
                { classId: 1, original: "person", alias: "", description: "", infoUrl: "", display: "person" },
                { classId: 2, original: "bicycle", alias: "", description: "", infoUrl: "", display: "bicycle" },
                { classId: 3, original: "car", alias: "", description: "", infoUrl: "", display: "car" },
                { classId: 4, original: "motorcycle", alias: "", description: "", infoUrl: "", display: "motorcycle" },
                { classId: 5, original: "airplane", alias: "", description: "", infoUrl: "", display: "airplane" },
                { classId: 6, original: "bus", alias: "", description: "", infoUrl: "", display: "bus" },
                { classId: 7, original: "train", alias: "", description: "", infoUrl: "", display: "train" },
                { classId: 8, original: "truck", alias: "", description: "", infoUrl: "", display: "truck" },
                { classId: 9, original: "boat", alias: "", description: "", infoUrl: "", display: "boat" },
                { classId: 10, original: "traffic light", alias: "", description: "", infoUrl: "",
                  display: "traffic light" },
                { classId: 11, original: "fire hydrant", alias: "", description: "", infoUrl: "",
                  display: "fire hydrant" },
                { classId: 12, original: "stop sign", alias: "", description: "", infoUrl: "",
                  display: "stop sign" },
                { classId: 13, original: "parking meter", alias: "", description: "", infoUrl: "",
                  display: "parking meter" },
                { classId: 14, original: "bench", alias: "", description: "", infoUrl: "", display: "bench" },
                { classId: 15, original: "bird", alias: "", description: "", infoUrl: "", display: "bird" },
                { classId: 16, original: "cat", alias: "helmet", description: "", infoUrl: "", display: "helmet" },
                { classId: 17, original: "dog", alias: "bird", description: "", infoUrl: "", display: "bird" },
                { classId: 18, original: "horse", alias: "", description: "", infoUrl: "", display: "horse" },
                { classId: 19, original: "sheep", alias: "", description: "", infoUrl: "", display: "sheep" },
                { classId: 20, original: "cow", alias: "", description: "", infoUrl: "", display: "cow" },
                { classId: 21, original: "elephant", alias: "", description: "", infoUrl: "", display: "elephant" },
                { classId: 27, original: "tie", alias: "", description: "", infoUrl: "", display: "tie" },
                { classId: 28, original: "suitcase", alias: "", description: "", infoUrl: "",
                  display: "suitcase" }
            ]
        }
        function forgetClass(id, classId) {}
        function forgetServerClasses(id) {}
        function setClassProperties(id, classId, alias, description, url) { return "" }
        function cloudAllowed(id) { return true }
        function allowCloud(id, allowed) {}
        function apiKey(id) { return "secret-key" }
        function setApiKey(id, key) {}
        function checkCloudAnswers(answers) { return { error: "", host: "serverless.roboflow.com" } }
        function createCloudPack(answers) { return "" }
        function testCloudPack(answers, photoUrl) {}
    }

    QtObject {
        id: uploadManagerObj
        property string editingPackId: packManagerObj.activeId
        property var destinations: [
            { id: "none", name: "None", host: "" },
            { id: "gcp", name: "Google Cloud", host: "example.com" },
            { id: "http", name: "Own server (HTTP)", host: "" },
            { id: "roboflow-dataset", name: "Roboflow dataset", host: "api.roboflow.com" }
        ]
        // Per-pack destination kind (follows editingPackId / active pack).
        property var packDestinationById: ({
            "builtin": "roboflow-dataset",
            "coco": "none",
            "robo": "roboflow-dataset",
            "flow": "http",
            "gcpreg": "gcp"
        })
        property var packDatasetById: ({
            "builtin": "very-long-dataset-slug-name",
            "robo": "model-robo"
        })
        property string destinationId: packDestinationById[editingPackId] || "none"
        property var active: destinationId === "roboflow-dataset"
                             ? ({ id: "roboflow-dataset", name: "Roboflow dataset", host: "api.roboflow.com" })
                             : destinationId === "http"
                               ? ({ id: "http", name: "Own server (HTTP)", host: "example.org" })
                               : destinationId === "huggingface-dataset"
                                 ? ({ id: "huggingface-dataset", name: "Hugging Face dataset", host: "huggingface.co",
                                      hosts: ["huggingface.co"] })
                                 : ({ id: "none", name: "None", host: "" })
        property bool allowed: false
        property string httpFileUrl: editingPackId === "flow" ? "https://example.org/upload" : ""
        property string httpAnnotationUrl: ""
        property string httpBody: "multipart"
        property string httpKeyHeader: ""
        property string httpApiKey: ""
        property string roboflowDataset: packDatasetById[editingPackId] || ""
        property string roboflowSplit: "train"
        property string roboflowApiKey: ""
        property string huggingFaceRepo: ""
        property string huggingFaceToken: ""
        property string photoSize: "original"
        property double duplicateBoxesIou: -1
        readonly property double duplicateBoxesMinIou: 0.2
        readonly property double duplicateBoxesMaxIou: 0.9
        readonly property double duplicateBoxesIouStep: 0.05
        readonly property double duplicateBoxesFallbackIou: 0.5
        property int imageQuality: 100
        // Per-pack Settings values; Send sheet must not mutate these when size/quality change.
        property var packPhotoSizeById: ({
            "builtin": "original",
            "coco": "1024",
            "robo": "2048",
            "flow": "original",
            "gcpreg": "original",
            "gcpdrop": "original"
        })
        property var packImageQualityById: ({
            "builtin": 100,
            "coco": 85,
            "robo": 90,
            "flow": 100,
            "gcpreg": 100,
            "gcpdrop": 100
        })
        property int photoSizeWriteCount: 0
        property bool resizeBeforeUpload: false
        property int resizeMaxSide: 1280
        signal editingPackChanged()
        signal destinationChanged()
        function isPublishableRoboflowKey(key) { return false }
        function hostAllowed(host) { return false }
        function setHostAllowed(host, allowed) {}
        function destinationIdForPack(id) { return packDestinationById[id] || "none" }
        function photoSizeForPack(id) { return packPhotoSizeById[id] || "original" }
        function imageQualityForPack(id) {
            return (packImageQualityById[id] !== undefined) ? packImageQualityById[id] : 100
        }
        function setPhotoSize(size) {
            photoSize = size
            packPhotoSizeById[editingPackId] = size
            photoSizeWriteCount += 1
            destinationChanged()
        }
        function packDestinationLabel(id) {
            const kind = destinationIdForPack(id)
            if (kind === "roboflow-dataset")
                return "Roboflow: " + (packDatasetById[id] || "dataset")
            if (kind === "http")
                return "Own server: example.org"
            return "None"
        }
        function gcpSendNeedsRegistrationForPack(packId, user) {
            return destinationIdForPack(packId) === "gcp" && !(user && String(user).trim().length)
        }
        function gcpSendNeedsRegistrationForOwners(ids, owners, user) {
            const map = owners || {}
            for (let i = 0; i < (ids || []).length; ++i) {
                const packId = ids[i]
                const raw = map[packId]
                const owner = (raw && typeof raw === "object") ? (raw.ownerPackId || "")
                                                               : (raw || "")
                if (owner && gcpSendNeedsRegistrationForPack(owner, user))
                    return true
            }
            return false
        }
        function cannotSendPackStatus(packId, user) {
            if (destinationIdForPack(packId) === "none")
                return { code: "NotSetUp", text: "Upload not set up for this pack." }
            return { code: "Ok", text: "" }
        }
    }

    QtObject {
        id: dataControllerObj
        signal annotationsExportFinished(bool success, string message)
        signal uploadLogFinished(bool success, string message)
        signal backupDatabaseSucceeded(string name)
        signal backupDatabaseFailed(string text)
        signal userCreationFinished(bool success, string message, string referral, int requestId)
        signal settingsSynced(bool success, string message, int requestId)
        signal fetchSettingsFromMainFinished(bool success, string message, int requestId)
        property var requests: [] // cloud requests made, in order
        property int currentProject: 0
        property string currentProjectName: ""
        function ownProjects() {
            return [{ projectId: 1, name: "Warehouse", classes: 3 },
                    { projectId: 2, name: "Garden", classes: 0 }]
        }
        function openProject(id) {
            const found = ownProjects().find(p => p.projectId === id)
            currentProject = found ? id : 0
            currentProjectName = found ? found.name : ""
            return !!found
        }
        signal projectModelChanged()
        function useProjectModel() {}
        function projectDetails(id) {
            const found = ownProjects().find(p => p.projectId === id)
            return found ? { projectId: id, name: found.name, description: "",
                             models: [{ packId: "builtin", name: "Sample pack 2026.10", used: true },
                                      { packId: "coco", name: "Everyday objects (COCO)",
                                        used: false }] } : ({})
        }
        function projectsToKeepBoxes(id) { return ownProjects().filter(p => p.projectId !== id) }
        function saveProject(id, name, description) { return "" }
        function isModelOfProject(packId) { return currentProject > 0 && packId === "builtin" }
        readonly property var recognisingModels: currentProject > 0 ? ["builtin"] : []
        function isCloudModel(packId) { return false }
        function ensurePhotoOpened(path) {}
        function thumbnailIfMade(path) { return "" }
        function setModelTicked(projectId, packId, ticked) { return true }
        function setAllModelsTicked(projectId, ticked) { return true }
        function addModelToProject(packId) { return true }
        property var projectOfPackHook: null
        function isProjectOfPack(projectId, packId) {
            return projectOfPackHook ? projectOfPackHook(projectId, packId) : false
        }
        function createProject(name, classLines, modelPackId) { return name.trim() === "" ? 0 : 3 }
        function clearCache() {}
        function backupDatabase() {}
        function exportAnnotations(url) {}
        function sendDatabaseBackup() {}
        function fetchObjectsInfo() { requests = requests.concat("classList") }
        function fetchUserSettings(user, fromMain, requestId) {
            requests = requests.concat("userSettings")
            fetchSettingsFromMainFinished(true, "", requestId)
        }
        function registerUser(email, invite, login, requestId) {}
        function uploadLog(user) {}
    }

    // AiModelController stand-in for ActionsMenu / SendSheet / SendingPopup
    QtObject {
        id: controllerObj
        property bool sendRunActive: false
        signal sendRunFatalStopped(string message)

        // Count-only path: same photo totals as sendSheetPackRows without building choices.
        function sendSheetPhotoCount(mode) {
            const open = mode === "project"
            return (open ? 2 : 9) + (open ? 1 : 4) + (open ? 3 : 22) + (open ? 2 : 5)
                    + (open ? 1 : 3)
        }
        property var packRowsHook: null
        function sendSheetPackRows(mode) {
            if (packRowsHook)
                return packRowsHook(mode)
            const active = packManagerObj.activeId
            // Three packs so the sheet must show all rows (and scroll if needed).
            function dest(owner, id, label, identity) {
                return { ownerPackId: owner, destinationId: id, label: label,
                         identity: identity, text: label, shortText: label, detailText: "" }
            }
            const base = [
                {
                    packId: "builtin",
                    packName: "Sample pack 2026.10 with a long title",
                    photoCount: mode === "project" ? 2 : 9,
                    destinationId: "roboflow-dataset",
                    destinationLabel: "Roboflow: very-long-dataset-slug-name",
                    setUp: true,
                    defaultOwnerPackId: "builtin",
                    defaultPhotoSize: "original",
                    defaultImageQuality: 100,
                    destinationChoices: [
                        dest("builtin", "roboflow-dataset",
                             "Roboflow: very-long-dataset-slug-name",
                             "roboflow-dataset|very-long-dataset-slug-name"),
                        dest("robo", "roboflow-dataset", "Roboflow: model-robo",
                             "roboflow-dataset|model-robo")
                    ]
                },
                {
                    packId: "coco",
                    packName: "Everyday objects (COCO)",
                    photoCount: mode === "project" ? 1 : 4,
                    destinationId: "none",
                    destinationLabel: "None",
                    setUp: false,
                    defaultOwnerPackId: "",
                    defaultPhotoSize: "1024",
                    defaultImageQuality: 85,
                    destinationChoices: [
                        dest("", "none", "None", "none"),
                        dest("builtin", "roboflow-dataset",
                             "Roboflow: very-long-dataset-slug-name",
                             "roboflow-dataset|very-long-dataset-slug-name"),
                        dest("robo", "roboflow-dataset", "Roboflow: model-robo",
                             "roboflow-dataset|model-robo")
                    ]
                },
                {
                    packId: "robo",
                    packName: "Model robo",
                    photoCount: mode === "project" ? 3 : 22,
                    destinationId: "roboflow-dataset",
                    destinationLabel: "Roboflow: model-robo",
                    setUp: true,
                    defaultOwnerPackId: "robo",
                    defaultPhotoSize: "2048",
                    defaultImageQuality: 90,
                    destinationChoices: [
                        dest("robo", "roboflow-dataset", "Roboflow: model-robo",
                             "roboflow-dataset|model-robo"),
                        dest("builtin", "roboflow-dataset",
                             "Roboflow: very-long-dataset-slug-name",
                             "roboflow-dataset|very-long-dataset-slug-name")
                    ]
                },
                // setUp but empty defaultOwner (GCP refused this pack): must not count when ticked.
                {
                    packId: "gcpdrop",
                    packName: "Other pack GCP drops",
                    photoCount: mode === "project" ? 2 : 5,
                    destinationId: "gcp",
                    destinationLabel: "Klamsy cloud (GCP)",
                    setUp: true,
                    defaultOwnerPackId: "",
                    defaultPhotoSize: "original",
                    defaultImageQuality: 100,
                    destinationChoices: [
                        dest("", "none", "Klamsy cloud (GCP) does not accept this pack", "none"),
                        dest("builtin", "roboflow-dataset",
                             "Roboflow: very-long-dataset-slug-name",
                             "roboflow-dataset|very-long-dataset-slug-name")
                    ]
                },
                // GCP own destination with empty SettingsManager.userName: Register to send.
                {
                    packId: "gcpreg",
                    packName: "GCP needs register",
                    photoCount: mode === "project" ? 1 : 3,
                    destinationId: "gcp",
                    destinationLabel: "Klamsy cloud (GCP)",
                    setUp: true,
                    defaultOwnerPackId: "gcpreg",
                    defaultPhotoSize: "original",
                    defaultImageQuality: 100,
                    destinationChoices: [
                        dest("gcpreg", "gcp", "Klamsy cloud (GCP)", "gcp"),
                        dest("builtin", "roboflow-dataset",
                             "Roboflow: very-long-dataset-slug-name",
                             "roboflow-dataset|very-long-dataset-slug-name")
                    ]
                }
            ]
            for (let i = 0; i < base.length; ++i) {
                // Tick packs whose own destination is offered (defaultOwner set); skip not-set-up
                // and GCP-refused rows — same rule as UploadManager::packSendRowsFromPhotos.
                base[i].checked = !!(base[i].setUp && base[i].defaultOwnerPackId)
            }
            // Active pack first (same order as UploadDestination::buildPackSendRows).
            const activeIdx = base.findIndex(function(row) { return row.packId === active })
            if (activeIdx > 0) {
                const activeRow = base.splice(activeIdx, 1)[0]
                base.unshift(activeRow)
            }
            return base
        }
        function sendSheetBreakdown() {
            return { neverSent: 1, failedEarlier: 27, boxesNotSent: 8, boxesChanged: 0,
                     text: "1 new · 27 failed earlier · 8 boxes not sent" }
        }
        // Optional hook for lifecycle tests (run is nested; sheet must already be closed).
        property var startSendFromSheetHook: null
        function startSendFromSheet(mode, ids, owners) {
            sendRunActive = true
            if (startSendFromSheetHook)
                startSendFromSheetHook(mode, ids, owners)
        }
        function setCallbackCounterToZero() {}
    }
    property alias controller: controllerObj
}
