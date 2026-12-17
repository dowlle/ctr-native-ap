#include "ap_lap_upload_http.h"

#include <array>
#include <atomic>
#include <cstdlib>
#include <memory>

#ifdef _WIN32
#include <windows.h>
#include <winhttp.h>
#else
#include <asio.hpp>
#include <asio/ssl.hpp>
#include <openssl/ssl.h>
#include <condition_variable>
#include <mutex>
#include <thread>
#endif

namespace ap_lap_upload
{
namespace
{
using Clock = std::chrono::steady_clock;

std::string Headers(const std::string &key, const Endpoint &endpoint)
{
	if (endpoint.logic)
		return "Content-Type: application/json\r\nAuthorization: Bearer " + key +
		       "\r\nX-CTR-Logic-Consent: 1\r\n";
	const bool relic = endpoint.relic;
	return std::string("Content-Type: ") + (relic ? "application/json" : kMediaType) +
	       "\r\nAuthorization: Bearer " + key + (relic ? "\r\nX-CTR-Relic-Consent: " : "\r\nX-CTR-Lap-Consent: ") + kConsent + "\r\n";
}

#ifdef _WIN32
std::wstring Wide(const std::string &ascii)
{
	return std::wstring(ascii.begin(), ascii.end());
}

struct InternetHandle
{
	HINTERNET handle;
	~InternetHandle() { if (handle) WinHttpCloseHandle(handle); }
};

struct WinReply
{
	explicit WinReply(const std::string &key, const std::vector<unsigned char> &bytes, const Endpoint &endpoint)
		: headers(Wide(Headers(key, endpoint))), body(bytes) {}

	const std::wstring headers;
	std::vector<unsigned char> body;
	HANDLE event = CreateEventW(nullptr, FALSE, FALSE, nullptr);
	std::atomic<unsigned> owners{1};
	std::atomic<DWORD> phase{0};

	~WinReply() { if (event) CloseHandle(event); }

	void Release()
	{
		if (owners.fetch_sub(1) == 1)
			delete this;
	}

	bool Wait(Clock::time_point deadline, DWORD target) const
	{
		const auto remaining = std::chrono::duration_cast<std::chrono::milliseconds>(deadline - Clock::now());
		return remaining.count() > 0 &&
		       WaitForSingleObject(event, static_cast<DWORD>(remaining.count())) == WAIT_OBJECT_0 &&
		       Clock::now() <= deadline && phase.load() == target;
	}
};

void CALLBACK WinUploadStatus(HINTERNET, DWORD_PTR context, DWORD status, LPVOID, DWORD)
{
	auto *reply = reinterpret_cast<WinReply *>(context);
	if (!reply)
		return;
	if (status == WINHTTP_CALLBACK_STATUS_HANDLE_CLOSING)
	{
		reply->Release();
		return;
	}
	if (status == WINHTTP_CALLBACK_STATUS_SENDREQUEST_COMPLETE ||
	    status == WINHTTP_CALLBACK_STATUS_HEADERS_AVAILABLE || status == WINHTTP_CALLBACK_STATUS_REQUEST_ERROR)
	{
		reply->phase = status;
		SetEvent(reply->event);
	}
}
#else
using Tcp = asio::ip::tcp;

// A platform DNS lookup may block in getaddrinfo even after cancellation.
// Keep at most one lookup outstanding, and put neither the key nor lap data
// in that thread. The caller gives up on schedule and cannot send late.
Tcp::resolver::results_type Resolve(const Endpoint &endpoint, Clock::time_point deadline)
{
	static std::atomic<bool> resolving{false};
	struct Lookup
	{
		std::mutex mutex;
		std::condition_variable ready;
		Tcp::resolver::results_type results;
		bool done = false;
	};
	auto lookup = std::make_shared<Lookup>();
	if (resolving.exchange(true))
		return {};
	try
	{
		std::thread([lookup, host = std::string(endpoint.host), port = std::string(endpoint.port)] {
			Tcp::resolver::results_type results;
			try
			{
				asio::io_context io;
				Tcp::resolver resolver(io);
				asio::error_code error;
				results = resolver.resolve(host, port, error);
			}
			catch (const std::exception &)
			{
			}
			{
				std::lock_guard<std::mutex> lock(lookup->mutex);
				lookup->results = std::move(results);
				lookup->done = true;
				resolving = false;
			}
			lookup->ready.notify_one();
		}).detach();
	}
	catch (...)
	{
		resolving = false;
		throw;
	}
	std::unique_lock<std::mutex> lock(lookup->mutex);
	if (!lookup->ready.wait_until(lock, deadline, [&] { return lookup->done; }))
		return {};
	return lookup->results;
}

// Closing the socket completes queued socket operations. Drain their handlers
// while the socket and each handler's captured references are still alive.
template <typename Start>
bool RunStage(asio::io_context &io, Clock::time_point deadline, Tcp::socket &socket, Start start)
{
	if (Clock::now() >= deadline)
		return false;
	asio::error_code error;
	bool done = false;
	io.restart();
	start([&](const asio::error_code &ec) {
		error = ec;
		done = true;
	});
	io.run_until(deadline);
	if (!done)
	{
		asio::error_code ignored;
		socket.close(ignored);
		io.restart();
		io.run();
		return false;
	}
	return !error && Clock::now() <= deadline;
}
#endif
}

int Post(const Endpoint &endpoint, const std::string &key, const std::vector<unsigned char> &body,
         std::chrono::milliseconds timeout)
{
	const char *path = endpoint.logic ? "/api/ctr/logic-reports/v1" :
	                   endpoint.relic ? "/api/ctr/relic-uploads/v1" : kPath;
	const auto deadline = Clock::now() + timeout;
#ifdef _WIN32
	const InternetHandle session{WinHttpOpen(L"ctr-native-ap-lap-upload", WINHTTP_ACCESS_TYPE_DEFAULT_PROXY,
	                                        WINHTTP_NO_PROXY_NAME, WINHTTP_NO_PROXY_BYPASS, WINHTTP_FLAG_ASYNC)};
	if (!session.handle)
		return 0;
	const InternetHandle connection{WinHttpConnect(session.handle, Wide(endpoint.host).c_str(),
	                                  static_cast<INTERNET_PORT>(std::atoi(endpoint.port)), 0)};
	if (!connection.handle)
		return 0;
	const InternetHandle request{WinHttpOpenRequest(connection.handle, L"POST", Wide(path).c_str(),
		nullptr, WINHTTP_NO_REFERER, WINHTTP_DEFAULT_ACCEPT_TYPES, WINHTTP_FLAG_SECURE)};
	DWORD disabled = WINHTTP_DISABLE_REDIRECTS | WINHTTP_DISABLE_COOKIES | WINHTTP_DISABLE_AUTHENTICATION;
	if (!request.handle || !WinHttpSetOption(request.handle, WINHTTP_OPTION_DISABLE_FEATURE, &disabled, sizeof disabled))
		return 0;

	const std::unique_ptr<WinReply, void (*)(WinReply *)> reply(new WinReply(key, body, endpoint),
		[](WinReply *value) { value->Release(); });
	DWORD_PTR context = reinterpret_cast<DWORD_PTR>(reply.get());
	if (!reply->event || !WinHttpSetOption(request.handle, WINHTTP_OPTION_CONTEXT_VALUE, &context, sizeof context) ||
	    WinHttpSetStatusCallback(request.handle, WinUploadStatus,
	        WINHTTP_CALLBACK_FLAG_ALL_COMPLETIONS | WINHTTP_CALLBACK_FLAG_HANDLES, 0) == WINHTTP_INVALID_STATUS_CALLBACK)
		return 0;
	// The request owns its context and buffers until HANDLE_CLOSING, even if
	// the caller's deadline has expired and the asynchronous request is closed.
	reply->owners.fetch_add(1);
	if (Clock::now() >= deadline ||
	    (!WinHttpSendRequest(request.handle, reply->headers.c_str(), static_cast<DWORD>(-1), reply->body.data(),
	                         static_cast<DWORD>(reply->body.size()), static_cast<DWORD>(reply->body.size()), context) &&
	     GetLastError() != ERROR_IO_PENDING) ||
	    !reply->Wait(deadline, WINHTTP_CALLBACK_STATUS_SENDREQUEST_COMPLETE) ||
	    (!WinHttpReceiveResponse(request.handle, nullptr) && GetLastError() != ERROR_IO_PENDING) ||
	    !reply->Wait(deadline, WINHTTP_CALLBACK_STATUS_HEADERS_AVAILABLE))
		return 0;
	DWORD status = 0;
	DWORD size = sizeof status;
	if (!WinHttpQueryHeaders(request.handle, WINHTTP_QUERY_STATUS_CODE | WINHTTP_QUERY_FLAG_NUMBER,
	                         WINHTTP_HEADER_NAME_BY_INDEX, &status, &size, WINHTTP_NO_HEADER_INDEX))
		return 0;
	return static_cast<int>(status);
#else
	try
	{
		asio::io_context io;
		asio::ssl::context context(asio::ssl::context::tls_client);
		// Steam Runtime installations can expose the system CA bundle at a
		// different path from the build host's OpenSSL defaults.
		const char *file = std::getenv("SSL_CERT_FILE");
		if (file && *file)
			context.load_verify_file(file);
		else
		{
			asio::error_code error;
			context.load_verify_file("/etc/ssl/certs/ca-certificates.crt", error);
			if (error)
				context.set_default_verify_paths();
		}
		asio::ssl::stream<asio::ip::tcp::socket> stream(io, context);
		if (!SSL_set_tlsext_host_name(stream.native_handle(), endpoint.host))
			return 0;
		stream.set_verify_mode(asio::ssl::verify_peer);
		stream.set_verify_callback(asio::ssl::host_name_verification(endpoint.host));

		const auto endpoints = Resolve(endpoint, deadline);
		if (endpoints.empty())
			return 0;
		auto &socket = stream.next_layer();
		if (!RunStage(io, deadline, socket, [&](auto complete) {
			asio::async_connect(stream.next_layer(), endpoints, [complete](const auto &ec, const auto &) {
				complete(ec);
			});
		}) || !RunStage(io, deadline, socket, [&](auto complete) {
			stream.async_handshake(asio::ssl::stream_base::client, complete);
		}))
			return 0;

		const std::string head = std::string("POST ") + path + " HTTP/1.1\r\nHost: " + endpoint.host +
			"\r\n" + Headers(key, endpoint) + "Connection: close\r\nContent-Length: " +
			std::to_string(body.size()) + "\r\n\r\n";
		const std::array<asio::const_buffer, 2> request = {asio::buffer(head), asio::buffer(body)};
		if (!RunStage(io, deadline, socket, [&](auto complete) {
			asio::async_write(stream, request, [complete](const auto &ec, size_t) { complete(ec); });
		}))
			return 0;
		asio::streambuf response(4096);
		if (!RunStage(io, deadline, socket, [&](auto complete) {
			asio::async_read_until(stream, response, "\r\n\r\n",
				[complete](const auto &ec, size_t) { complete(ec); });
		}))
			return 0;
		std::istream input(&response);
		std::string line;
		std::getline(input, line);
		if (line.size() < 14 || (line.compare(0, 9, "HTTP/1.1 ") && line.compare(0, 9, "HTTP/1.0 ")) ||
		    line[9] < '1' || line[9] > '5' || line[10] < '0' || line[10] > '9' ||
		    line[11] < '0' || line[11] > '9' || line[12] != ' ' || line.back() != '\r')
			return 0;
		return (line[9] - '0') * 100 + (line[10] - '0') * 10 + line[11] - '0';
	}
	catch (const std::exception &)
	{
		return 0;
	}
#endif
}
}
