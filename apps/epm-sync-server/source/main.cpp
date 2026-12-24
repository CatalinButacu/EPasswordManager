#include <chrono>
#include <cstdio>
#include <exception>
#include <stdexcept>

#include "dynamo_store.hpp"
#include <aws/core/Aws.h>
#include <aws/lambda-runtime/runtime.h>

namespace
{
  auto invoke(const aws::lambda_runtime::invocation_request& event, epm::sync::DynamoStore& store)
      -> aws::lambda_runtime::invocation_response
  {
    const auto now = std::chrono::floor<std::chrono::seconds>(std::chrono::system_clock::now()).time_since_epoch();
    const auto request = epm::sync::request_from_event(event.payload, now.count());
    const auto response =
        request ? epm::sync::handle(*request, store)
                : epm::sync::HttpResponse{400, {{"content-type", "application/json"}}, R"({"error":"invalid event"})"};
    auto payload = epm::sync::response_to_event(response);
    if (payload.empty())
    {
      throw std::runtime_error("Could not serialize Lambda response");
    }
    return aws::lambda_runtime::invocation_response::success(payload, "application/json");
  }
}

// ---------------------------------------------------------------------------------------------------------------------

auto main() -> int
{
  const Aws::SDKOptions options;
  Aws::InitAPI(options);
  int result = 0;
  try
  {
    epm::sync::DynamoStore store;
    aws::lambda_runtime::run_handler(
        [&store](const aws::lambda_runtime::invocation_request& event) -> aws::lambda_runtime::invocation_response
        {
          try
          {
            return invoke(event, store);
          }
          catch (const std::exception& error)
          {
            std::fprintf(stderr, "Sync invocation failed: %s\n", error.what());
            return aws::lambda_runtime::invocation_response::failure("Sync request failed", "SyncError");
          }
        });
  }
  catch (const std::exception& error)
  {
    std::fprintf(stderr, "Sync server failed: %s\n", error.what());
    result = 1;
  }
  Aws::ShutdownAPI(options);
  return result;
}
