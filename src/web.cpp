#include "web.h"

#include <SD.h>
#include <WebServer.h>
#include <WiFi.h>
#include <time.h>

#include "config.h"
#include "coredump.h"
#include "ezshare.h"
#include "firmware.h"
#include "log.h"
#include "sd.h"
#include "settings.h"
#include "state.h"

namespace {

WebServer server(80);

constexpr const char* kFilesPrefix = "/files";

// Paths are relative to the microSD root. Hidden entries (the bridge's .bridge/ folder)
// and in-progress .part files are never served or listed.
bool isServable(const String& path) {
    if (path.indexOf("/.") >= 0 || path.endsWith(".part")) return false;
    return true;
}

// The microSD path a URL names: "/" for /files and /files/, "/a/b" for /files/a/b. Empty for any
// other URL, and for one that reaches outside the card's files or into a hidden or .part entry.
String servedPath(const String& url) {
    const String decoded = WebServer::urlDecode(url);
    if (decoded == kFilesPrefix) return "/";
    if (!decoded.startsWith(String(kFilesPrefix) + "/")) return "";
    const String path = decoded.substring(strlen(kFilesPrefix));
    if (path.indexOf("..") >= 0 || !isServable(path)) return "";
    return path;
}

String httpDate(time_t t) {
    char buf[40];
    tm g{};
    gmtime_r(&t, &g);
    strftime(buf, sizeof(buf), "%a, %d %b %Y %H:%M:%S GMT", &g);
    return String(buf);
}

// Calls `visit` with each entry of the folder at `path`, skipping hidden entries and .part files.
void forEachServable(const String& path, const std::function<void(const SdEntry&)>& visit) {
    forEachEntry(path, [&](const SdEntry& e) {
        if (!e.name.startsWith(".") && !e.name.endsWith(".part")) visit(e);
    });
}

// Sends the index page for `path` in chunks. DATALOG/ gains a folder every night, so the page
// keeps growing.
void sendIndex(const String& path) {
    server.setContentLength(CONTENT_LENGTH_UNKNOWN);
    server.send(200, "text/html", "<html><body><pre>\n");
    forEachServable(path, [](const SdEntry& e) {
        const String href = e.isDir ? e.name + "/" : e.name;
        server.sendContent("<a href=\"" + href + "\">" + href + "</a>\n");
    });
    server.sendContent("</pre></body></html>\n");
    server.sendContent("");
}

// Readies a client for a response body. Nagle's algorithm holds back a short final write until
// the client ACKs, and clients delay their ACKs, so it's off. The core disconnects the client
// when a write makes no progress for 10 s. That timeout is hardcoded, and rclone resumes the
// download with a Range request.
void prepareToSend(NetworkClient& client) { client.setNoDelay(true); }

// Writes `len` bytes of `f`, from where it's positioned, to the client.
void sendBytes(fs::File& f, uint32_t len) {
    uint8_t buf[512];
    while (len > 0) {
        const size_t n = f.read(buf, std::min<uint32_t>(sizeof(buf), len));
        if (n == 0 || server.client().write(buf, n) != n) return;
        len -= n;
    }
}

void sendFile(const String& path) {
    fs::File f = SD.open(path, "r");
    if (!f) {
        server.send(404, "text/plain", "not found\n");
        return;
    }
    server.sendHeader("Last-Modified", httpDate(f.getLastWrite()));
    // A client resumes a cut-off download with a Range request. Without one, rclone appended a
    // whole second copy of the file and threw both away.
    server.sendHeader("Accept-Ranges", "bytes");
    const String rangeHeader = server.header("Range");
    const auto range = ezshare::requestedRange(std::string_view(rangeHeader.c_str(), rangeHeader.length()), f.size());
    if (server.method() == HTTP_GET && range) {
        const uint32_t len = range->last - range->first + 1;
        f.seek(range->first);
        server.sendHeader("Content-Range", "bytes " + String(range->first) + "-" + String(range->last) + "/" +
                                               String(static_cast<uint32_t>(f.size())));
        server.setContentLength(len);
        prepareToSend(server.client());
        server.send(206, "application/octet-stream", "");
        sendBytes(f, len);
    } else if (server.method() == HTTP_HEAD) {
        server.setContentLength(f.size());
        server.send(200, "application/octet-stream", "");
    } else {
        prepareToSend(server.client());
        server.streamFile(f, "application/octet-stream");
    }
    f.close();
}

void handleFiles() {
    const String uri = server.uri();
    const String path = servedPath(uri);
    if (path.isEmpty()) {
        server.send(404, "text/plain", "not found\n");
        return;
    }
    if (!metrics.sdOk) {
        server.send(503, "text/plain", "sd card unavailable\n");
        return;
    }

    if (path.endsWith("/")) {
        const String dirPath = path.length() > 1 ? path.substring(0, path.length() - 1) : path;
        if (dirPath != "/" && !SD.exists(dirPath)) {
            server.send(404, "text/plain", "not found\n");
            return;
        }
        sendIndex(dirPath);
        return;
    }
    if (fs::File f = SD.open(path, "r")) {
        const bool isDir = f.isDirectory();
        f.close();
        if (isDir) {
            server.sendHeader("Location", uri + "/");
            server.send(301, "text/plain", "");
            return;
        }
    }
    sendFile(path);
}

void metric(String& out, const char* name, const char* type, const char* help) {
    out += "# HELP ";
    out += name;
    out += ' ';
    out += help;
    out += "\n# TYPE ";
    out += name;
    out += ' ';
    out += type;
    out += '\n';
}

void handleMetrics() {
    String out;
    out.reserve(2048);

    metric(out, "ezshare_bridge_sync_last_success_timestamp_seconds", "gauge",
           "Unix time of the last sync that finished with nothing pending.");
    out += "ezshare_bridge_sync_last_success_timestamp_seconds " + String(metrics.lastSuccessEpoch) + "\n";

    metric(out, "ezshare_bridge_sync_runs_total", "counter", "Sync runs by how they ended.");
    for (int i = 0; i < static_cast<int>(SyncResult::Count); ++i) {
        out += "ezshare_bridge_sync_runs_total{result=\"";
        out += resultLabel(static_cast<SyncResult>(i));
        out += "\"} " + String(metrics.runs[i]) + "\n";
    }

    metric(out, "ezshare_bridge_files_downloaded_total", "counter", "Files copied from the card.");
    out += "ezshare_bridge_files_downloaded_total " + String(metrics.filesDownloaded) + "\n";
    metric(out, "ezshare_bridge_bytes_downloaded_total", "counter", "Bytes copied from the card.");
    out += "ezshare_bridge_bytes_downloaded_total " + String(static_cast<unsigned long long>(metrics.bytesDownloaded)) + "\n";
    metric(out, "ezshare_bridge_pending_files", "gauge", "Files the last sync left to copy.");
    out += "ezshare_bridge_pending_files " + String(metrics.pendingFiles) + "\n";
    metric(out, "ezshare_bridge_probes_total", "counter", "Requests that asked the card whether a file exists.");
    out += "ezshare_bridge_probes_total " + String(metrics.probes) + "\n";
    metric(out, "ezshare_bridge_sync_duration_seconds", "gauge", "How long the last sync took.");
    out += "ezshare_bridge_sync_duration_seconds " + String(metrics.lastSyncSeconds) + "\n";

    metric(out, "ezshare_bridge_sd_ok", "gauge", "Whether the bridge's microSD mounted.");
    out += "ezshare_bridge_sd_ok " + String(metrics.sdOk ? 1 : 0) + "\n";
    if (metrics.sdFreeMeasured) {
        metric(out, "ezshare_bridge_sd_free_bytes", "gauge", "Free space on the bridge's microSD after the last sync.");
        out += "ezshare_bridge_sd_free_bytes " + String(static_cast<unsigned long long>(metrics.sdFreeBytes)) + "\n";
    }

    metric(out, "ezshare_bridge_wifi_rssi_dbm", "gauge", "Signal strength by network.");
    out += "ezshare_bridge_wifi_rssi_dbm{network=\"home\"} " + String(WiFi.RSSI()) + "\n";
    if (metrics.ezshareSeen) {
        out += "ezshare_bridge_wifi_rssi_dbm{network=\"ezshare\"} " + String(metrics.ezshareRssi) + "\n";
    }

    metric(out, "ezshare_bridge_coredump_present", "gauge", "Whether flash holds a core dump.");
    out += "ezshare_bridge_coredump_present " + String(coredumpPresent() ? 1 : 0) + "\n";

    metric(out, "ezshare_bridge_uptime_seconds", "gauge", "Seconds since boot.");
    out += "ezshare_bridge_uptime_seconds " + String(millis() / 1000) + "\n";
    metric(out, "ezshare_bridge_free_heap_bytes", "gauge", "Free heap.");
    out += "ezshare_bridge_free_heap_bytes " + String(ESP.getFreeHeap()) + "\n";
    metric(out, "ezshare_bridge_build_info", "gauge", "Firmware version and build ID.");
    out += "ezshare_bridge_build_info{version=\"" BRIDGE_VERSION "\",build_id=\"" + buildId() + "\"} 1\n";

    server.send(200, "text/plain; version=0.0.4", out);
}

void handleLog() {
    fs::File f = openLog();
    if (!f) {
        server.send(404, "text/plain", "no log yet\n");
        return;
    }
    prepareToSend(server.client());
    server.streamFile(f, "application/x-ndjson");
    f.close();
}

// Answers WebDAV PROPFIND, so rclone's webdav backend gets every file's size and date from one
// request per folder instead of a HEAD per file. PROPFIND is the only DAV method the bridge
// implements. The server handles every other DAV method as a GET.
void handlePropfind() {
    // WebServer reads request bodies only for POST and similar methods. A PROPFIND body names the
    // properties the client wants, but every response includes the same few, so this reads the
    // body and discards it. Closing the connection with the body unread makes the TCP stack send a
    // reset, which can truncate the response.
    const long bodyLength = server.header("Content-Length").toInt();
    NetworkClient& client = server.client();
    const uint32_t deadline = millis() + 2000;
    for (long left = bodyLength; left > 0 && client.connected() && static_cast<int32_t>(deadline - millis()) > 0;) {
        if (client.read() >= 0) {
            --left;
        } else {
            delay(1);
        }
    }

    String path = servedPath(server.uri());
    if (path.length() > 1 && path.endsWith("/")) path.remove(path.length() - 1);
    fs::File f;
    if (path.isEmpty() || !metrics.sdOk || !(f = SD.open(path, "r"))) {
        server.send(404, "text/plain", "not found\n");
        return;
    }
    const String base = String(kFilesPrefix) + (path == "/" ? "" : path);

    prepareToSend(server.client());
    server.setContentLength(CONTENT_LENGTH_UNKNOWN);
    server.send(207, "application/xml; charset=utf-8",
                "<?xml version=\"1.0\" encoding=\"utf-8\"?>\n<D:multistatus xmlns:D=\"DAV:\">\n");
    // One small write per entry made each wait for the client's delayed ACK, about 170 ms, so a
    // night's folder took over a minute. Entries go out a TCP segment's worth at a time.
    std::string out;
    const auto flushIfFull = [&] {
        if (out.size() < 1400) return;
        server.sendContent(out.data(), out.size());
        out.clear();
    };
    if (!f.isDirectory()) {
        out += ezshare::davResponse(base.c_str(), false, f.size(), httpDate(f.getLastWrite()).c_str());
    } else {
        out += ezshare::davResponse((base + "/").c_str(), true, 0, "");
        if (server.header("Depth") != "0") {
            forEachServable(path, [&](const SdEntry& e) {
                const String href = base + "/" + e.name + (e.isDir ? "/" : "");
                out += ezshare::davResponse(href.c_str(), e.isDir, e.size, httpDate(e.modified).c_str());
                flushIfFull();
            });
        }
    }
    f.close();
    out += "</D:multistatus>\n";
    server.sendContent(out.data(), out.size());
    server.sendContent("");
}

bool restartRequested = false;

// Checks the request's Digest login against the OTA password. Returns true on a match; otherwise
// asks the client to log in and returns false.
// The login stops other devices on the network from reading or erasing a core dump, and from
// restarting the bridge over and over. Each restart starts a sync. Digest auth sends a hash of the
// password instead of the password.
bool authorized() {
    if (server.authenticate("bridge", settings().otaPassword.c_str())) return true;
    server.requestAuthentication(DIGEST_AUTH);
    return false;
}

// Restarting starts a sync right away.
void handleRestart() {
    if (!authorized()) return;
    logEvent("info", "restart_requested", {});
    server.send(202, "text/plain", "restarting\n");
    restartRequested = true;
}

// Streams the core dump. The dump contains every task's stack, which can include Wi-Fi keys, so this
// handler requires the login too.
void handleGetCoredump() {
    if (!authorized()) return;
    if (!coredumpPresent()) return server.send(404, "text/plain", "no core dump\n");
    NetworkClient& client = server.client();
    prepareToSend(client);
    bool headersSent = false;
    const bool sent = sendCoredump(
        [&headersSent](size_t size) {
            server.setContentLength(size);
            server.sendHeader("Content-Disposition", "attachment; filename=\"coredump.bin\"");
            server.send(200, "application/octet-stream", "");
            headersSent = true;
        },
        client);
    // After the handler sends the 200 headers, it can't report a flash read error as a 500, so the
    // client gets a truncated body.
    if (!sent && !headersSent) server.send(500, "text/plain", "can't read the core dump\n");
}

void handleDeleteCoredump() {
    if (!authorized()) return;
    if (!eraseCoredump()) return server.send(500, "text/plain", "can't erase the core dump\n");
    logEvent("info", "coredump_erased", {});
    server.send(204);
}

}  // namespace

void startWeb() {
    static const char* kHeaders[] = {"Range", "Depth", "Content-Length"};
    server.collectHeaders(kHeaders, 3);
    server.on("/metrics", HTTP_GET, handleMetrics);
    server.on("/log", HTTP_GET, handleLog);
    server.on("/restart", HTTP_POST, handleRestart);
    server.on("/coredump", HTTP_GET, handleGetCoredump);
    server.on("/coredump", HTTP_DELETE, handleDeleteCoredump);
    server.onNotFound([] { server.method() == HTTP_PROPFIND ? handlePropfind() : handleFiles(); });
    server.begin();
}

void handleWeb() {
    server.handleClient();
    if (restartRequested) {
        delay(200);  // let the reply reach the client
        ESP.restart();
    }
}
