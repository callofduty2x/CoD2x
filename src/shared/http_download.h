#ifndef HTTP_DOWNLOAD_H
#define HTTP_DOWNLOAD_H

#include "http_client.h"

#include <atomic>
#include <cstdio>
#include <string>
#include <thread>

#define HTTP_DOWNLOAD_MAX_REDIRECTS     5
#define HTTP_DOWNLOAD_STALL_TIMEOUT_MS  30000   // no data received for this long

/**
 * Downloads one file, follows redirects and detects incomplete files.
 * download() blocks. start() runs it on a background thread: read the state until it is not Running, then join().
 *
 * magic: the file must start with these bytes, for hosts returning a html page with status 200 (NULL = any file)
 *
 * The file is downloaded only over https from a host with a valid certificate, also after a redirect. A http url is
 * asked over https. verify = false takes any url and certificate, for files of a game server.
 */
class HttpDownload {
  public:
    enum State { Idle, Running, Finished, Failed };

    bool download(const std::string& url, const std::string& path, const char* magic, bool verify = true) {
        reset();
        verifyTls = verify;
        return run(url, path, magic);
    }

    void start(const std::string& url, const std::string& path, const char* magic, bool verify = true) {
        cancel();
        reset();
        verifyTls = verify;
        thread = new std::thread(&HttpDownload::run, this, url, path, magic);
    }

    // Stops the download and waits for the thread, the file stays on the disk
    void cancel() {
        cancelled = true;
        join();
    }

    // Waits for the thread and returns to Idle
    void join() {
        if (thread) {
            thread->join();
            delete thread;  // kept as a pointer, a running thread must not be destroyed when the process exits
            thread = NULL;
        }
        state = Idle;
    }

    State getState() const { return state; }
    size_t getDownloaded() const { return downloaded; }
    size_t getTotal() const { return total; }         // 0 if not known yet
    const std::string& getError() const { return error; }   // only when Failed

    // The size matches Content-Length. Without Content-Length a cut connection also ends as Finished.
    bool isComplete() const { return total > 0 && downloaded == total; }

    // Failed because the connection was lost in the middle of the file, a new download can succeed. False for every
    // other error (HTTP status, no connection, timeout, file can not be written, cancelled).
    bool isInterrupted() const { return interrupted; }

  private:
    std::thread* thread = NULL;
    std::atomic<State> state{Idle};
    std::atomic<bool> cancelled{false};
    std::atomic<size_t> downloaded{0};
    std::atomic<size_t> total{0};
    std::atomic<bool> interrupted{false};
    std::string error;
    bool verifyTls = true;  // only changed while the thread does not run

    void reset() {
        cancelled = false;
        interrupted = false;
        downloaded = 0;
        total = 0;
        error.clear();
        state = Running;
    }

    static bool hasMagic(const std::string& path, const char* magic) {
        char buffer[16] = {0};
        size_t length = strlen(magic);
        if (length > sizeof(buffer))
            return false;

        FILE* f = fopen(path.c_str(), "rb");
        if (!f)
            return false;
        size_t read = fread(buffer, 1, length, f);
        fclose(f);
        return read == length && memcmp(buffer, magic, length) == 0;
    }

    // One request, sets the error on failure. Redirect is set if the file is somewhere else.
    void fetch(const std::string& url, FILE* f, std::string* redirect) {
        bool running = true;
        uint64_t lastData = mg_millis();

        // Must be the last local, it can still call the callbacks when it is destroyed
        HttpClient client;
        client.verifyTls = verifyTls;
        client.headers.push_back("User-Agent: CoD2x");
        client.onRedirect = [&](const std::string& location) {
            *redirect = location;
            running = false;
        };
        client.downloadFile(url.c_str(),
            [&](const char* data, size_t length, size_t, size_t size) {
                lastData = mg_millis();
                size_t written = fwrite(data, 1, length, f);
                downloaded += written;
                total = size;
                if (written != length) {
                    error = "Failed to write the file";
                    running = false;
                }
            },
            [&](const HttpClient::Response&) {
                running = false;
            },
            [&](const std::string& message) {
                // Stopping the client below also reports the closed connection, the first error is the real one
                if (error.empty()) {
                    error = message;
                    interrupted = downloaded < total;   // total is known once a part of the file was received
                }
                running = false;
            },
            0, 0    // a big file can take very long, the stall check below is the timeout
        );

        while (running) {
            client.poll(50);

            if (cancelled) {
                error = "Cancelled";
                return;
            }
            if (mg_millis() - lastData > HTTP_DOWNLOAD_STALL_TIMEOUT_MS) {
                error = "Timeout";
                return;
            }
        }
    }

    bool run(std::string url, std::string path, const char* magic) {
        FILE* f = fopen(path.c_str(), "wb");
        if (!f) {
            error = "Failed to open '" + path + "' for writing";
            state = Failed;
            return false;
        }

        bool done = false;
        for (int i = 0; i <= HTTP_DOWNLOAD_MAX_REDIRECTS && !done && error.empty(); i++) {
            // Without TLS there is no certificate, anybody on the way could change the file
            if (verifyTls && !mg_url_is_ssl(url.c_str()))
                url.replace(0, url.find("://"), "https");

            std::string redirect;
            fetch(url, f, &redirect);

            if (redirect.empty()) {
                done = true;
            } else {
                url = HttpClient::resolve_redirect(url, redirect);
                if (url.empty())
                    error = "Invalid redirect";     // only a fragment
            }
        }
        if (fclose(f) != 0 && error.empty())
            error = "Failed to write the file";

        if (error.empty()) {
            if (!done)
                error = "Too many redirects";
            else if (downloaded == 0)
                error = "Received an empty file";
            else if (magic && !hasMagic(path, magic))
                error = "Unexpected file content";
        }

        state = error.empty() ? Finished : Failed;
        return error.empty();
    }
};

#endif
