#include "ap_lap_upload_http.h"

#include <chrono>
#include <cstdlib>
#include <sstream>

#ifdef _WIN32
#include <windows.h>
#include <winhttp.h>
#else
#include <asio.hpp>
#include <asio/ssl.hpp>
#include <openssl/ssl.h>
#endif

namespace ap_lap_upload
{
namespace
{
std::string Headers(const std::string &key)
{
	return std::string("Content-Type: ") + kMediaType +
	       "\r\nAuthorization: Bearer " + key + "\r\nX-CTR-Lap-Consent: " + kConsent + "\r\n";
}

#ifdef _WIN32
std::wstring Wide(const std::string &ascii)
{
	return std::wstring(ascii.begin(), ascii.end());
}
#else
// Drain the handler before returning after timeout. The socket and each
// handler's references stay alive throughout cancellation.
template <typename Start, typename Cancel>
bool RunStage(asio::io_context &io, std::chrono::steady_clock::time_point deadline, Start start, Cancel cancel)
{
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
		cancel();
		io.restart();
		io.run();
		return false;
	}
	return !error;
}
#endif
}

int Post(const Endpoint &endpoint, const std::string &key, const std::vector<unsigned char> &body)
{
#ifdef _WIN32
	HINTERNET session = WinHttpOpen(L"ctr-native-ap-lap-upload", WINHTTP_ACCESS_TYPE_DEFAULT_PROXY,
	                                WINHTTP_NO_PROXY_NAME, WINHTTP_NO_PROXY_BYPASS, 0);
	if (!session)
		return 0;
	DWORD status = 0;
	HINTERNET connection = WinHttpConnect(session, Wide(endpoint.host).c_str(),
	                                     static_cast<INTERNET_PORT>(std::atoi(endpoint.port)), 0);
	HINTERNET request = connection ? WinHttpOpenRequest(connection, L"POST", Wide(kPath).c_str(),
		nullptr, WINHTTP_NO_REFERER, WINHTTP_DEFAULT_ACCEPT_TYPES, WINHTTP_FLAG_SECURE) : nullptr;
	DWORD disabled = WINHTTP_DISABLE_REDIRECTS | WINHTTP_DISABLE_COOKIES | WINHTTP_DISABLE_AUTHENTICATION;
	if (request && WinHttpSetTimeouts(request, 8000, 8000, 8000, 8000) &&
	    WinHttpSetOption(request, WINHTTP_OPTION_DISABLE_FEATURE, &disabled, sizeof disabled) &&
	    WinHttpSendRequest(request, Wide(Headers(key)).c_str(), static_cast<DWORD>(-1),
	                       const_cast<unsigned char *>(body.data()), static_cast<DWORD>(body.size()),
	                       static_cast<DWORD>(body.size()), 0) &&
	    WinHttpReceiveResponse(request, nullptr))
	{
		DWORD size = sizeof status;
		if (!WinHttpQueryHeaders(request, WINHTTP_QUERY_STATUS_CODE | WINHTTP_QUERY_FLAG_NUMBER,
		                         WINHTTP_HEADER_NAME_BY_INDEX, &status, &size, WINHTTP_NO_HEADER_INDEX))
			status = 0;
	}
	if (request)
		WinHttpCloseHandle(request);
	if (connection)
		WinHttpCloseHandle(connection);
	WinHttpCloseHandle(session);
	return static_cast<int>(status);
#else
	try
	{
		asio::io_context io;
		asio::ssl::context context(asio::ssl::context::tls_client);
		// Steam Runtime installations can expose the system CA bundle at a
		// different path from the build host's OpenSSL defaults.
		if (const char *file = std::getenv("SSL_CERT_FILE"))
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

		const auto deadline = std::chrono::steady_clock::now() + std::chrono::seconds(15);
		asio::ip::tcp::resolver resolver(io);
		asio::ip::tcp::resolver::results_type endpoints;
		if (!RunStage(io, deadline, [&](auto complete) {
			resolver.async_resolve(endpoint.host, endpoint.port, [&, complete](const auto &ec, auto result) {
				endpoints = std::move(result);
				complete(ec);
			});
		}, [&] { resolver.cancel(); }))
			return 0;
		auto cancelSocket = [&] {
			asio::error_code ignored;
			stream.next_layer().close(ignored);
		};
		if (!RunStage(io, deadline, [&](auto complete) {
			asio::async_connect(stream.next_layer(), endpoints, [complete](const auto &ec, const auto &) {
				complete(ec);
			});
		}, cancelSocket) || !RunStage(io, deadline, [&](auto complete) {
			stream.async_handshake(asio::ssl::stream_base::client, complete);
		}, cancelSocket))
			return 0;

		const std::string head = std::string("POST ") + kPath + " HTTP/1.1\r\nHost: " + endpoint.host +
			"\r\n" + Headers(key) + "Connection: close\r\nContent-Length: " +
			std::to_string(body.size()) + "\r\n\r\n";
		const std::array<asio::const_buffer, 2> request = {asio::buffer(head), asio::buffer(body)};
		if (!RunStage(io, deadline, [&](auto complete) {
			asio::async_write(stream, request, [complete](const auto &ec, size_t) { complete(ec); });
		}, cancelSocket))
			return 0;
		asio::streambuf response(4096);
		if (!RunStage(io, deadline, [&](auto complete) {
			asio::async_read_until(stream, response, "\r\n\r\n",
				[complete](const auto &ec, size_t) { complete(ec); });
		}, cancelSocket))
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
