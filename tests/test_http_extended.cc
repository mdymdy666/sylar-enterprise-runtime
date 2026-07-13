#include "../sylar/http/http.h"
#include "../sylar/http/http_parser.h"
#include "../sylar/http/servlet.h"

#include <assert.h>
#include <string.h>

void test_request_response_observable()
{
    sylar::http::HttpRequest::ptr req(new sylar::http::HttpRequest);
    req->setMethod(sylar::http::HttpMethod::POST);
    req->setPath("/submit");
    req->setQuery("a=1&name=sylar");
    req->setHeader("Content-Type", "application/x-www-form-urlencoded");
    req->setHeader("Cookie", "sid=abc; theme=dark");
    req->setBody("score=99");

    assert(req->getParamAs<int>("a", 0) == 1);
    assert(req->getParam("name") == "sylar");
    assert(req->getParamAs<int>("score", 0) == 99);
    assert(req->getCookie("sid") == "abc");
    assert(req->getCookie("missing", "def") == "def");

    auto rsp = req->createResponse();
    rsp->setStatus(sylar::http::HttpStatus::OK);
    rsp->setHeader("Content-Type", "application/json");
    rsp->setBody("{\"ok\":true}");
    std::string text = rsp->toString();
    assert(text.find("HTTP/1.1 200 OK") != std::string::npos);
    assert(text.find("content-length: 11") != std::string::npos);
}

void test_parser_normal_and_error()
{
    const char data[] =
        "GET /hello?name=sylar HTTP/1.1\r\n"
        "Host: example.com\r\n"
        "Cookie: a=1; b=2\r\n"
        "\r\n";
    char buf[sizeof(data)];
    memcpy(buf, data, sizeof(data));

    sylar::http::HttpRequestParser parser;
    size_t nparse = parser.execute(buf, strlen(data));
    assert(nparse == strlen(data));
    assert(parser.isFinished());
    assert(!parser.hasError());
    auto req = parser.getData();
    assert(req->getPath() == "/hello");
    assert(req->getParam("name") == "sylar");
    assert(req->getCookie("b") == "2");

    const char bad[] = "BADMETHOD / HTTP/1.1\r\n\r\n";
    char bad_buf[sizeof(bad)];
    memcpy(bad_buf, bad, sizeof(bad));
    sylar::http::HttpRequestParser bad_parser;
    bad_parser.execute(bad_buf, strlen(bad));
    assert(bad_parser.hasError());
}

void test_servlet_dispatch()
{
    sylar::http::ServletDispatch dispatch;
    dispatch.addServlet("/exact", [](sylar::http::HttpRequest::ptr,
                                     sylar::http::HttpResponse::ptr rsp,
                                     sylar::http::HttpSession::ptr) {
        rsp->setBody("exact");
        return 0;
    });
    dispatch.addGlobServlet("/api/*", [](sylar::http::HttpRequest::ptr req,
                                         sylar::http::HttpResponse::ptr rsp,
                                         sylar::http::HttpSession::ptr) {
        rsp->setBody("glob:" + req->getPath());
        return 0;
    });

    sylar::http::HttpRequest::ptr req(new sylar::http::HttpRequest);
    sylar::http::HttpResponse::ptr rsp(new sylar::http::HttpResponse);
    req->setPath("/exact");
    dispatch.handle(req, rsp, nullptr);
    assert(rsp->getBody() == "exact");

    req.reset(new sylar::http::HttpRequest);
    rsp.reset(new sylar::http::HttpResponse);
    req->setPath("/api/v1");
    dispatch.handle(req, rsp, nullptr);
    assert(rsp->getBody() == "glob:/api/v1");

    req.reset(new sylar::http::HttpRequest);
    rsp.reset(new sylar::http::HttpResponse);
    req->setPath("/not-found");
    dispatch.handle(req, rsp, nullptr);
    assert(rsp->getStatus() == sylar::http::HttpStatus::NOT_FOUND);
}

int main()
{
    test_request_response_observable();
    test_parser_normal_and_error();
    test_servlet_dispatch();
    return 0;
}
