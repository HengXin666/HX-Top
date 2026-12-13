// What any page may ask the window for: navigate, confirm ending processes, toasts, about and update dialogs
pragma Singleton
import QtQuick

QtObject {
    signal goRequested(string id)
    signal confirmEndRequested(var pids, string title)
    signal toastRequested(string text)
    signal aboutRequested()
    function go(id) { goRequested(id) }
    function confirmEnd(pids, title) { confirmEndRequested(pids, title || "") }
    function toast(text) { toastRequested(text) }
    function about() { aboutRequested() }
}
