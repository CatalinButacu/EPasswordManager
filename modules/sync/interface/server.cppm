module;

#include <cstdint>
#include <map>
#include <string>

export module epm.sync:server;

import :store;

export namespace epm::sync
{
  inline namespace v0
  {
    struct HttpRequest
    {
      std::string method;
      std::string path;
      std::map<std::string, std::string> headers;
      std::string body;
      std::int64_t now = 0;
    };

    struct HttpResponse
    {
      int status = 200;
      std::map<std::string, std::string> headers;
      std::string body;
    };

    [[nodiscard]] auto handle(const HttpRequest& request, Store& store) -> HttpResponse;
  }
}
