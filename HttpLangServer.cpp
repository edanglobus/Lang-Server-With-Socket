#define _CRT_SECURE_NO_WARNINGS
#define _WINSOCK_DEPRECATED_NO_WARNINGS
#pragma comment(lib, "Ws2_32.lib")

#include <iostream>
#include <winsock2.h>
#include <string.h>
#include <string>
#include <cctype>
#include <map>
#include <sstream>
#include <fstream>
#include <vector>
#include <io.h>
#include <time.h>

using namespace std;

struct StatusInfo { int code; const char* reason; };

const int PORT = 8080;
const int MAX_SOCKETS = 60;
const int EMPTY = 0;
const int LISTEN = 1;
const int RECEIVE = 2;
const int IDLE = 3;
const int SEND = 4;
const int sendBuffSize = 65536;
const int timeOut = 120;

enum HttpMethod {
	HTTP_UNKNOWN = 0,
	HTTP_OPTIONS,
	HTTP_GET,
	HTTP_HEAD,
	HTTP_POST,
	HTTP_PUT,
	HTTP_DELETE,
	HTTP_TRACE
};

enum HttpStatus {
	HTTP_200_OK = 200,
	HTTP_201_Created = 201,
	HTTP_204_No_Content = 204,
	HTTP_400_Bad_Request = 400,
	HTTP_404_Not_Found = 404,
	HTTP_403_Forbidden = 403,
	HTTP_406_Not_Acceptable = 406,
	HTTP_411_Length_Required = 411,
	HTTP_500_Internal_Server_Error = 500,
	HTTP_501_Not_Implemented = 501,
	HTTP_505_HTTP_Version_Not_Supported = 505
};

struct ClientRequest
{
	HttpMethod method;
	string uri;
	string version;
	map<string, string> headers;
	string body;
	string originalRequest;
	size_t reqLen;
};

struct SocketState
{
	SOCKET id;			// Socket handle
	int	recv;			// Receiving?
	int	send;			// Sending?
	int reqCount;
	char buffer[sendBuffSize];
	int len;
	ClientRequest request;
	time_t lastActivity;
	bool fullMessageArrived = true;
};
static std::string normalizeQueryValue(const std::string& s);
static int hexVal(char c);

bool addSocket(SOCKET id, int what);
void removeSocket(int index);
void acceptConnection(int index);
bool receiveMessage(int index);
void sendMessage(int index);
string getQueryData(string query_params, string key);
string getQueryStr(const string& uri);
map<string, string> getHeadersMap(string headers);
HttpMethod parseHttpMethod(const char* start, size_t len);
StatusInfo getStatusInfo(HttpStatus s);
vector<string> splitUriPath(const string& uri);
bool handleRequest(int index);
void handlePostReq(int index, char* sendBuff);
void handleGetAndHeadReq(int index, char* sendBuff);
void handleDeleteReq(int index, char* sendBuff);
void handlePutReq(int index, char* sendBuff);
void handleTraceReq(int index, char* sendBuff);
void handleOptionsReq(int index, char* sendBuff);
void buildResponse(char* sendBuff, HttpStatus statusCode, const char* contentType, const string& body, int index, const string& extraHeaders);
const char* rfc1123_date();

string readFile(const string& filename);
int createFile(const std::string& filename, const std::string& body);
bool deleteFile(const std::string& filename);

struct SocketState sockets[MAX_SOCKETS] = { 0 };
int socketsCount = 0;
map<string, int> files = { {"index.html",0}, {"lang-en.html",1}, {"lang-he.html",2}, {"lang-fr.html",3} };

void main()
{
	// Initialize Winsock (Windows Sockets).

	// Create a WSADATA object called wsaData.
	// The WSADATA structure contains information about the Windows 
	// Sockets implementation.
	WSAData wsaData;

	// Call WSAStartup and return its value as an integer and check for errors.
	// The WSAStartup function initiates the use of WS2_32.DLL by a process.
	// First parameter is the version number 2.2.
	// The WSACleanup function destructs the use of WS2_32.DLL by a process.
	if (NO_ERROR != WSAStartup(MAKEWORD(2, 2), &wsaData))
	{
		cout << "Server: Error at WSAStartup()\n";
		return;
	}

	// Server side:
	// Create and bind a socket to an internet address.
	// Listen through the socket for incoming connections.

	// After initialization, a SOCKET object is ready to be instantiated.

	// Create a SOCKET object called listenSocket. 
	// For this application:	use the Internet address family (AF_INET), 
	//							streaming sockets (SOCK_STREAM), 
	//							and the TCP/IP protocol (IPPROTO_TCP).
	SOCKET listenSocket = socket(AF_INET, SOCK_STREAM, IPPROTO_TCP);

	// Check for errors to ensure that the socket is a valid socket.
	// Error detection is a key part of successful networking code. 
	// If the socket call fails, it returns INVALID_SOCKET. 
	// The if statement in the previous code is used to catch any errors that
	// may have occurred while creating the socket. WSAGetLastError returns an 
	// error number associated with the last error that occurred.
	if (INVALID_SOCKET == listenSocket)
	{
		cout << "Server: Error at socket(): " << WSAGetLastError() << endl;
		WSACleanup();
		return;
	}

	// For a server to communicate on a network, it must bind the socket to 
	// a network address.

	// Need to assemble the required data for connection in sockaddr structure.

	// Create a sockaddr_in object called serverService. 
	sockaddr_in serverService;
	// Address family (must be AF_INET - Internet address family).
	serverService.sin_family = AF_INET;
	// IP address. The sin_addr is a union (s_addr is a unsigned long 
	// (4 bytes) data type).
	// inet_addr (Iternet address) is used to convert a string (char *) 
	// into unsigned long.
	// The IP address is INADDR_ANY to accept connections on all interfaces.
	serverService.sin_addr.s_addr = INADDR_ANY;
	// IP Port. The htons (host to network - short) function converts an
	// unsigned short from host to TCP/IP network byte order 
	// (which is big-endian).
	serverService.sin_port = htons(PORT);

	// Bind the socket for client's requests.

	// The bind function establishes a connection to a specified socket.
	// The function uses the socket handler, the sockaddr structure (which
	// defines properties of the desired connection) and the length of the
	// sockaddr structure (in bytes).
	if (SOCKET_ERROR == bind(listenSocket, (SOCKADDR*)&serverService, sizeof(serverService)))
	{
		cout << "Server: Error at bind(): " << WSAGetLastError() << endl;
		closesocket(listenSocket);
		WSACleanup();
		return;
	}

	// Listen on the Socket for incoming connections.
	// This socket accepts only one connection (no pending connections 
	// from other clients). This sets the backlog parameter.
	if (SOCKET_ERROR == listen(listenSocket, 5))
	{
		cout << "Server: Error at listen(): " << WSAGetLastError() << endl;
		closesocket(listenSocket);
		WSACleanup();
		return;
	}
	addSocket(listenSocket, LISTEN);

	// Accept connections and handles them one by one.
	while (true)
	{
		// The select function determines the status of one or more sockets,
		// waiting if necessary, to perform asynchronous I/O. Use fd_sets for
		// sets of handles for reading, writing and exceptions. select gets "timeout" for waiting
		// and still performing other operations (Use NULL for blocking). Finally,
		// select returns the number of descriptors which are ready for use (use FD_ISSET
		// macro to check which descriptor in each set is ready to be used).
		fd_set waitRecv;
		FD_ZERO(&waitRecv);
		for (int i = 0; i < MAX_SOCKETS; i++)
		{
			if ((sockets[i].recv == LISTEN) || (sockets[i].recv == RECEIVE))
				FD_SET(sockets[i].id, &waitRecv);
		}

		fd_set waitSend;
		FD_ZERO(&waitSend);
		for (int i = 0; i < MAX_SOCKETS; i++)
		{
			if (sockets[i].send == SEND)
				FD_SET(sockets[i].id, &waitSend);
		}

		//
		// Wait for interesting event.
		// Note: First argument is ignored. The fourth is for exceptions.
		// And as written above the last is a timeout, hence we are blocked if nothing happens.
		//
		
		int nfd;
		struct timeval tv;
		tv.tv_sec = 1;  
		tv.tv_usec = 0;

		nfd = select(0, &waitRecv, &waitSend, NULL, &tv);


		if (nfd == SOCKET_ERROR)
		{
			cout << "Server: Error at select(): " << WSAGetLastError() << endl;
			WSACleanup();
			return;
		}

		for (int i = 0; i < MAX_SOCKETS && nfd > 0; i++)
		{
			if (FD_ISSET(sockets[i].id, &waitRecv))
			{
	
				nfd--;
				switch (sockets[i].recv)
				{
				case LISTEN:
					acceptConnection(i);
					break;
				case RECEIVE:
					sockets[i].fullMessageArrived = receiveMessage(i);
					break;

				}

			}
		}

		for (int i = 0; i < MAX_SOCKETS && nfd > 0; i++)
		{
			if (FD_ISSET(sockets[i].id, &waitSend))
			{
				nfd--;
				switch (sockets[i].send)
				{
				case SEND:
					sendMessage(i);
					break;
				}
			}
		}

		time_t now = time(NULL);
		for (int i = 0; i < MAX_SOCKETS; i++) {
			if (sockets[i].recv == RECEIVE && !(sockets[i].fullMessageArrived)) {
				double diff = difftime(now, sockets[i].lastActivity);
				if (diff > timeOut) {  // 120 seconds = 2 minutes
					cout << "Socket " << i << " timed out. Closing55555." << endl;
					removeSocket(i);
				}
			}
		}
	}

	// Closing connections and Winsock.
	cout << "Server: Closing Connection.\n";
	closesocket(listenSocket);
	WSACleanup();
}

bool addSocket(SOCKET id, int what)
{
	//
	// Set the socket to be in non-blocking mode.
	//
	unsigned long flag = 1;
	if (ioctlsocket(id, FIONBIO, &flag) != 0)
	{
		cout << "Server: Error at ioctlsocket(): " << WSAGetLastError() << endl;
	}

	for (int i = 0; i < MAX_SOCKETS; i++)
	{
		if (sockets[i].recv == EMPTY)
		{
			sockets[i].id = id;
			sockets[i].recv = what;
			sockets[i].send = IDLE;
			sockets[i].len = 0;
			sockets[i].request.method = HTTP_UNKNOWN;
			socketsCount++;
			return (true);
		}
	}
	return (false);
}

void removeSocket(int index)
{
	sockets[index].recv = EMPTY;
	sockets[index].send = EMPTY;
	closesocket(sockets[index].id);
	socketsCount--;
}

void acceptConnection(int index)
{
	SOCKET id = sockets[index].id;
	struct sockaddr_in from;		// Address of sending partner
	int fromLen = sizeof(from);

	SOCKET msgSocket = accept(id, (struct sockaddr*)&from, &fromLen);
	if (INVALID_SOCKET == msgSocket)
	{
		cout << "Server: Error at accept(): " << WSAGetLastError() << endl;
		return;
	}
	cout << "Server: Client " << inet_ntoa(from.sin_addr) << ":" << ntohs(from.sin_port) << " is connected." << endl;



	if (addSocket(msgSocket, RECEIVE) == false)
	{
		cout << "\t\tToo many connections, dropped!\n";
		closesocket(id);
	}
	return;
}

bool receiveMessage(int index)
{
	sockets[index].lastActivity = time(NULL);

	SOCKET msgSocket = sockets[index].id;
	bool validRequest = true;

	int len = sockets[index].len;
	int bytesRecv = recv(msgSocket, &sockets[index].buffer[len], sizeof(sockets[index].buffer) - len, 0);

	if (SOCKET_ERROR == bytesRecv)
	{
		cout << "Server: Error at recv(): " << WSAGetLastError() << endl;
		closesocket(msgSocket);
		removeSocket(index);
		return false;
	}
	if (bytesRecv == 0)
	{
		closesocket(msgSocket);
		removeSocket(index);
		return false;
	}
	else
	{
		sockets[index].buffer[len + bytesRecv] = '\0'; //add the null-terminating to make it a string
		cout << "Server: Recieved: " << bytesRecv << " bytes of \"" << &sockets[index].buffer[len] << "\" message.\n";
		sockets[index].len += bytesRecv;

		return handleRequest(index);
	
	}

}

void sendMessage(int index)
{
	int bytesSent = 0;
	char sendBuff[sendBuffSize];

	SOCKET msgSocket = sockets[index].id;

	int method = sockets[index].request.method;
	switch (method) {
	case HTTP_GET:
	case HTTP_HEAD:
		handleGetAndHeadReq(index, sendBuff);
		break;
	case HTTP_POST:
		handlePostReq(index, sendBuff);
		break;
	case HTTP_TRACE:
		handleTraceReq(index, sendBuff);
		break;
	case HTTP_OPTIONS:
		handleOptionsReq(index, sendBuff);
		break;
	case HTTP_PUT:
		handlePutReq(index, sendBuff);
		break;
	case HTTP_DELETE:
		handleDeleteReq(index, sendBuff);
		break;
	default:
		buildResponse(sendBuff, HTTP_400_Bad_Request, "text/plain; charset=UTF-8", "Doesnt Support This Method", index, "");
	}

	bytesSent = send(msgSocket, sendBuff, (int)strlen(sendBuff), 0);
	if (SOCKET_ERROR == bytesSent)
	{
		cout << "Server: Error at send(): " << WSAGetLastError() << endl;
		return;
	}

	cout << "Server: Sent: " << bytesSent << "\\" << strlen(sendBuff) << " bytes of \n\"" << sendBuff << "\" message.\n";


	// If there are still bytes to be sent, then go to SEND state.
	if (sockets[index].len > 0) {
		sockets[index].send = IDLE;
		sockets[index].recv = IDLE;
		handleRequest(index);
	}
	else 
		removeSocket(index);
	sockets[index].reqCount--;
}

HttpMethod parseHttpMethod(const char* start, size_t len) {
	if (len == 3 && strncmp(start, "GET", 3) == 0)        return HTTP_GET;
	if (len == 4 && strncmp(start, "HEAD", 4) == 0)       return HTTP_HEAD;
	if (len == 4 && strncmp(start, "POST", 4) == 0)       return HTTP_POST;
	if (len == 3 && strncmp(start, "PUT", 3) == 0)        return HTTP_PUT;
	if (len == 6 && strncmp(start, "DELETE", 6) == 0)     return HTTP_DELETE;
	if (len == 7 && strncmp(start, "OPTIONS", 7) == 0)    return HTTP_OPTIONS;
	if (len == 5 && strncmp(start, "TRACE", 5) == 0)      return HTTP_TRACE;
	return HTTP_UNKNOWN;
}

bool handleRequest(int index) {
	int contentLength = 0;
	// Try to find end of request-line (CRLF)
			// RFC 2616 uses CRLF; we’ll look for "\r\n"
	char* reqStart = sockets[index].buffer;
	char* lineEnd = strstr(reqStart, "\r\n");
	if (!lineEnd) {
		// request-line not complete yet; wait for more data
		return false;
	}

	std::string requestLine(reqStart, (size_t)(lineEnd - reqStart)); // בלי CRLF
	std::istringstream iss(requestLine);

	std::string methodStr, uri, version;
	if (!(iss >> methodStr >> uri >> version)) {
		return false;
	}

	sockets[index].request.method = parseHttpMethod(methodStr.c_str(), methodStr.size());
	sockets[index].request.uri = uri;
	sockets[index].request.version = version;


	char* headersStart = lineEnd + 2;
	char* headersEnd = strstr(headersStart, "\r\n\r\n");
	if (!headersEnd) {
		// headers not complete yet; wait for more data
		return false;
	}
	string headers(headersStart, headersEnd - headersStart);
	sockets[index].request.headers = getHeadersMap(headers);


	if (sockets[index].request.headers.find("Content-Length") != sockets[index].request.headers.end()) {

		contentLength = atoi(sockets[index].request.headers.find("Content-Length")->second.c_str());
	}
	char* bodyStart = headersEnd + 4;

	int have = sockets[index].len - (int)(bodyStart - sockets[index].buffer);

	//if not all data received yet, wait for more data
	if (have < contentLength)
	{
		return false;
	}
	sockets[index].reqCount++;
	sockets[index].send = SEND;

		std::string body_params(bodyStart, contentLength);
		sockets[index].request.body = body_params;
	
		size_t totalRequestSize = (bodyStart - sockets[index].buffer) + contentLength;
		sockets[index].request.originalRequest = string(sockets[index].buffer, totalRequestSize);
		sockets[index].request.reqLen = totalRequestSize;
		memmove(sockets[index].buffer, sockets[index].buffer + totalRequestSize, sockets[index].len - totalRequestSize);
		sockets[index].len -= (int)totalRequestSize;
	
	return true;
}

void handlePostReq(int index, char* sendBuff) {
	int contentLength = atoi(sockets[index].request.headers["Content-Length"].c_str());
	

	// No body in POST
	if (contentLength == 0) {
		buildResponse(sendBuff, HTTP_204_No_Content, "text/plain; charset=UTF-8", "", index, "");
	}
	else {
		buildResponse(sendBuff, HTTP_204_No_Content, "text/plain; charset=UTF-8", "", index, "");
		cout << "\nbody: " << sockets[index].request.body << "\n" << endl;
	}
}

void handleGetAndHeadReq(int index, char* sendBuff) {
	string uri = sockets[index].request.uri;
	string queryParams = getQueryStr(uri);
	string langContent = getQueryData(queryParams, "lang");
	string firstSeg("");
	string secondSeg("");
	vector<string> splitedURI = splitUriPath(uri);

	if (splitedURI.size() == 2) {
		firstSeg = splitedURI[0];
		secondSeg = splitedURI[1];
	}

	string filePath;
	if (langContent == "en") {
		filePath = "lang-en.html";
	}
	else if (langContent == "fr") {
		filePath = "lang-fr.html";
	}
	else if (langContent == "he") {
		filePath = "lang-he.html";
	}
	else if (firstSeg == "files" && files.find(secondSeg) != files.end()) {
		filePath = secondSeg;
	}
	else {
		filePath = "index.html";
	}

	string body = readFile(filePath);

	
	if(filePath == "index.html")
		buildResponse(sendBuff, HTTP_404_Not_Found, "text/html; charset=UTF-8", body, index, "");
	else {
		if (sockets[index].request.method == HTTP_GET) 
			buildResponse(sendBuff, HTTP_200_OK, "text/html; charset=UTF-8", body, index, "");
		else
			buildResponse(sendBuff, HTTP_204_No_Content, "text/html; charset=UTF-8", "", index, "");

	}
		
}

string readFile(const string& filename) {
	ifstream file(filename);
	if (!file.is_open()) {
		return "<html><body><h1>404 Not Found</h1></body></html>";
	}
	stringstream buffer;
	buffer << file.rdbuf();
	file.close();
	return buffer.str();
}

string getQueryStr(const string& uri) {
	// Find position of '?'
	size_t queryPos = uri.find('?');

	// If '?' not found, return empty string
	if (queryPos == string::npos) {
		return "";
	}

	// Return substring after '?'
	return uri.substr(queryPos + 1);
}

string getQueryData(string query_params, string key) {
	int size = (int)query_params.length();
	int key_length = (int)key.length();

	for (int i = 0; i + key_length <= size; ++i) {
		if (!(i == 0 || query_params[i - 1] == '&')) continue;

		if (strncmp(&query_params[i], key.c_str(), key_length) != 0) continue;

		int eq = i + key_length;
		if (eq >= size || query_params[eq] != '=') continue;

		int j = eq + 1;
		while (j < size && query_params[j] != '&') ++j;

		string value = query_params.substr(eq + 1, j - (eq + 1));
		return normalizeQueryValue(value);
	}

	return ""; // לא נמצא
}

static int hexVal(char c) {
	if (c >= '0' && c <= '9') return c - '0';
	if (c >= 'A' && c <= 'F') return c - 'A' + 10;
	if (c >= 'a' && c <= 'f') return c - 'a' + 10;
	return -1;
}

static std::string normalizeQueryValue(const std::string& s) {
	std::string out;
	out.reserve(s.size());
	for (size_t i = 0; i < s.size(); ++i) {
		unsigned char ch = (unsigned char)s[i];

		if (ch == '+') { out.push_back(' '); continue; }

		if (ch == '%' && i + 2 < s.size()) {
			int hi = hexVal(s[i + 1]), lo = hexVal(s[i + 2]);
			if (hi >= 0 && lo >= 0) {
				unsigned char b = (unsigned char)((hi << 4) | lo);
				// אחרי פענוח—איחוד כל רווח־לבן לרווח רגיל
				out.push_back(std::isspace(b) ? ' ' : (char)b);
				i += 2;
				continue;
			}
		}

		out.push_back(std::isspace(ch) ? ' ' : (char)ch);
	}
	return out;
}

map<string, string> getHeadersMap(string headers) {
	map<string, string> headersMap;
	size_t pos = 0;
	while (pos < headers.length()) {
		size_t endOfLine = headers.find("\r\n", pos);
		if (endOfLine == string::npos) {
			endOfLine = headers.length();
		}
		size_t colonPos = headers.find(':', pos);
		if (colonPos != string::npos && colonPos < endOfLine) {
			string name = headers.substr(pos, colonPos - pos);
			string value = headers.substr(colonPos + 1, endOfLine - colonPos - 1);
			//delete leading and trailing whitespace
			name.erase(0, name.find_first_not_of(" \t"));
			name.erase(name.find_last_not_of(" \t") + 1);
			value.erase(0, value.find_first_not_of(" \t"));
			value.erase(value.find_last_not_of(" \t") + 1);
			headersMap[name] = value;
		}
		pos = endOfLine + 2; // move to the start of the next line
	}
	return headersMap;
}

void handleDeleteReq(int index, char* sendBuff) {
	SocketState socket = sockets[index];
	string uri = socket.request.uri;
	vector<string> splitedURI = splitUriPath(uri);

	if (splitedURI.size() == 2) {
		string firstSegment = splitedURI[0];
		string secondSegment = splitedURI[1];

		if (firstSegment == "files" && deleteFile(secondSegment)) {
			buildResponse(sendBuff, HTTP_204_No_Content, "text/plain; charset=UTF-8", "", index, "");
			return;
		}
	}

	buildResponse(sendBuff, HTTP_406_Not_Acceptable, "text/plain; charset=UTF-8", "URI not supported: " + uri, index, "");
	return;
}

void handlePutReq(int index, char* sendBuff) {
	SocketState socket = sockets[index];
	string uri = socket.request.uri;
	vector<string> splitedURI = splitUriPath(uri);
	
	if (splitedURI.size() == 2) {
		string firstSegment = splitedURI[0];
		string secondSegment = splitedURI[1];

		if (firstSegment == "files") {
			int resCF = createFile(secondSegment, socket.request.body);
			if (resCF == 2) {
				if (files.find(secondSegment) != files.end()) {
					buildResponse(sendBuff, HTTP_204_No_Content, "text/plain; charset=UTF-8", "", index, "");
				}
				else {
					files[secondSegment] = files.size();
					buildResponse(sendBuff, HTTP_201_Created, "text/plain; charset=UTF-8", "", index, "");
				}
				
			}
			else if (resCF == 1) {
				buildResponse(sendBuff, HTTP_403_Forbidden, "text/plain; charset=UTF-8", "", index, "");
			}
			else {
				buildResponse(sendBuff, HTTP_500_Internal_Server_Error, "text/plain; charset=UTF-8", "", index, "");
			}
			return;
		}
	}
	
	buildResponse(sendBuff, HTTP_406_Not_Acceptable, "text/plain; charset=UTF-8", "URI not supported: " + uri, index,"");
	return;
}

vector<string> splitUriPath(const string& uri) {
	vector<string> parts;
	stringstream ss(uri);
	string segment;

	while (getline(ss, segment, '/')) {
		if (!segment.empty()) { // skip empty parts (e.g. leading '/')
			parts.push_back(segment);
		}
	}

	return parts;
}

void handleTraceReq(int index, char* sendBuff) {

	SOCKET s = sockets[index].id;
	auto& H = sockets[index].request.headers;
	int cl = 0;
	auto it = H.find("Content-Length");
	if (it == H.end()) it = H.find("content-length");
	if (it != H.end()) cl = atoi(it->second.c_str());
	if (cl > 0) {
		buildResponse(sendBuff, HTTP_400_Bad_Request, "text/plain; charset=UTF-8", "", index, "");
		return;
	}
	buildResponse(sendBuff, HTTP_200_OK, "message/http", sockets[index].request.originalRequest + "\r\n", index, "");
}

void handleOptionsReq(int index, char* sendBuff) {
	const char* allow = "OPTIONS, GET, HEAD, POST, PUT, DELETE, TRACE";
	const bool isStar = (sockets[index].request.uri == "/*");

	const char* body = isStar ? "" : "OPTIONS received; no special options supported.";
	
	if(isStar)
		buildResponse(sendBuff, HTTP_204_No_Content, "text/plain; charset=UTF-8", body, index, "");
	else
	buildResponse(sendBuff, HTTP_200_OK, "text/plain; charset=UTF-8", body, index, string("Allow: ") + allow + "\r\n");
}
// Build HTTP response according to RFC2616
void buildResponse(char* sendBuff, HttpStatus statusCode,  const char* contentType, const string& body, int index, const string& extraHeaders) {
	StatusInfo st = getStatusInfo(statusCode);
	string connectionStr = "keep-alive";
	if(sockets[index].len == 0)
		connectionStr = "close";


	_snprintf(sendBuff, sendBuffSize,
			"HTTP/1.1 %d %s\r\n"
			"Date: %s\r\n"
			"Content-Type: %s\r\n"
			"Content-Length: %u\r\n"
			"%s"
			"Cache-Control: no-store\r\n"
			"Connection: %s\r\n"
			"\r\n"
			"%s",
			st.code, st.reason,
			rfc1123_date(),
			contentType,
			(unsigned)body.size(),
			extraHeaders.c_str(),
			connectionStr.c_str(),
			body.c_str()
		);
	
}

StatusInfo getStatusInfo(HttpStatus s) {
	switch (s) {
	case HTTP_200_OK:
		return { 200, "OK" };
	case HTTP_201_Created:
		return { 201, "Created" };
	case HTTP_204_No_Content:
		return { 204, "No Content" };
	case HTTP_400_Bad_Request:
		return { 400, "Bad Request" };
	case HTTP_403_Forbidden:
		return { 403, "Forbidden" };
	case HTTP_404_Not_Found:
		return { 404, "Not Found" };
	case HTTP_406_Not_Acceptable:
		return { 406, "Not Acceptable" };
	case HTTP_411_Length_Required:
		return { 411, "Length Required" };
	case HTTP_500_Internal_Server_Error:
		return { 500, "Internal Server Error" };
	};
}

const char* rfc1123_date() {
		static char buf[64];
		std::time_t t = std::time(nullptr);
		std::tm gmt;
		gmtime_s(&gmt, &t);
		std::strftime(buf, sizeof(buf), "%a, %d %b %Y %H:%M:%S GMT", &gmt);
		return buf;
}

int createFile(const std::string& filename, const std::string& body) {
	auto itr = files.find(filename);
	
	if (itr != files.end() && itr->second < 3) {
		return 1;
	}
	std::ofstream outFile(filename);  // Open file for writing
	if (!outFile) {
		return 0;
	}

	outFile << body;  // Write content to file
	outFile.close();  // Close the file
	return 2;
}

bool deleteFile(const std::string& filename) {
	auto itr = files.find(filename);
	if (itr != files.end() && itr->second > 3 && std::remove(filename.c_str()) == 0) {
		files.erase(filename);
		return true;
	}
	return false; // file not found in dict
}


	