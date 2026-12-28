#pragma once

#include <esp_crt_bundle.h>
#include <esp_http_client.h>
#include <network_error.h>

#include <climits>
#include <cerrno>
#include <cstdlib>
#include <string>

namespace deskbot_fw {

// SD transfer worker only. Unlike the generic network HTTP wrapper, this
// client passes its deadline into TLS connect as well as body I/O. A single
// worker owns the socket and cleanup; no receive-task join is needed.
class SdTransferHttp final {
public:
    explicit SdTransferHttp(const std::string& url, int rx_buffer_size = 1024) {
        esp_http_client_config_t cfg{};
        cfg.url = url.c_str();
        cfg.timeout_ms = 20000;
        cfg.crt_bundle_attach = esp_crt_bundle_attach;
        cfg.buffer_size = rx_buffer_size > 0 ? rx_buffer_size : 1024;
        cfg.buffer_size_tx = 1024;
        cfg.disable_auto_redirect = true;
        handle_ = esp_http_client_init(&cfg);
    }
    ~SdTransferHttp() {
        if (handle_ != nullptr) {
            esp_http_client_cleanup(handle_);
        }
    }
    SdTransferHttp(const SdTransferHttp&) = delete;
    SdTransferHttp& operator=(const SdTransferHttp&) = delete;

    bool Ready() const { return handle_ != nullptr; }
    void SetTimeout(int timeout_ms) {
        if (handle_ != nullptr) {
            Remember(esp_http_client_set_timeout_ms(handle_, timeout_ms));
        }
    }
    void SetHeader(const std::string& key, const std::string& value) {
        if (key == "Content-Length") {
            char* end = nullptr;
            const unsigned long length = std::strtoul(value.c_str(), &end, 10);
            if (value.empty() || *end != '\0' || length > INT_MAX) {
                error_ = ESP_ERR_INVALID_ARG;
                return;
            }
            content_length_ = static_cast<int>(length);
        }
        if (handle_ != nullptr) {
            Remember(esp_http_client_set_header(handle_, key.c_str(), value.c_str()));
        }
    }
    NetworkResult<> Open(const std::string& method, const std::string& url) {
        if (!Ready()) return std::unexpected(NetworkError::FromErrno(ENOMEM));
        if (error_ != ESP_OK) return std::unexpected(NetworkError::FromEsp(error_));
        if (method != "GET" && method != "POST") {
            return std::unexpected(NetworkError::InvalidArgument());
        }
        Remember(esp_http_client_set_url(handle_, url.c_str()));
        Remember(esp_http_client_set_method(handle_, method == "POST" ? HTTP_METHOD_POST : HTTP_METHOD_GET));
        if (error_ != ESP_OK) return std::unexpected(NetworkError::FromEsp(error_));
        const auto err = esp_http_client_open(handle_, content_length_);
        if (err != ESP_OK) return std::unexpected(NetworkError::FromEsp(err));
        return {};
    }
    NetworkResult<int> GetStatusCode() {
        if (!Ready()) return std::unexpected(NetworkError::FromErrno(ENOMEM));
        if (!headers_fetched_) {
            if (esp_http_client_fetch_headers(handle_) < 0) {
                return std::unexpected(NetworkError::FromEsp(ESP_FAIL));
            }
            headers_fetched_ = true;
        }
        const int status = esp_http_client_get_status_code(handle_);
        if (status <= 0) return std::unexpected(NetworkError::FromEsp(ESP_FAIL));
        return status;
    }
    int64_t ContentLength() const {
        return handle_ ? esp_http_client_get_content_length(handle_) : -1;
    }
    bool Complete() const {
        return handle_ && esp_http_client_is_complete_data_received(handle_);
    }
    bool LastReadWasAgain() const { return last_read_again_; }
    NetworkResult<int> Read(char* buffer, size_t size) {
        last_read_again_ = false;
        errno = 0;
        const int result = esp_http_client_read(handle_, buffer, static_cast<int>(size));
        if (result == -ESP_ERR_HTTP_EAGAIN ||
            (result < 0 && (errno == EAGAIN || errno == EWOULDBLOCK))) {
            last_read_again_ = true;
            return std::unexpected(NetworkError::FromEsp(ESP_ERR_HTTP_EAGAIN));
        }
        if (result < 0) return std::unexpected(NetworkError::FromEsp(ESP_FAIL));
        return result;
    }
    NetworkResult<int> Write(const char* buffer, size_t size) {
        size_t sent = 0;
        while (sent < size) {
            const int result = esp_http_client_write(handle_, buffer + sent, static_cast<int>(size - sent));
            if (result <= 0) return std::unexpected(NetworkError::FromEsp(ESP_FAIL));
            sent += static_cast<size_t>(result);
        }
        return static_cast<int>(sent);
    }
    void Close() {
        if (handle_ != nullptr) esp_http_client_close(handle_);
    }

private:
    void Remember(esp_err_t err) { if (error_ == ESP_OK) error_ = err; }
    esp_http_client_handle_t handle_ = nullptr;
    esp_err_t error_ = ESP_OK;
    int content_length_ = 0;
    bool headers_fetched_ = false;
    bool last_read_again_ = false;
};

}  // namespace deskbot_fw
