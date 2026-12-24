#include <chrono>
#include <cstdio>
#include <exception>
#include <stdexcept>

#include "dynamo_store.hpp"
#include <aws/core/Aws.h>
#include <aws/lambda-runtime/runtime.h>

namespace
{
  using LambdaRequest = aws::lambda_runtime::invocation_request;
  using LambdaResponse = aws::lambda_runtime::invocation_response;

  auto invoke(const LambdaRequest& event, epm::sync::DynamoStore& store) -> LambdaResponse
  {
    const auto now = std::chrono::floor<std::chrono::seconds>(std::chrono::system_clock::now());
    const auto epoch_time = now.time_since_epoch();
    const auto request = epm::sync::request_from_event(event.payload, epoch_time.count());
    const auto response = request ? epm::sync::handle(*request, store)
                                  : epm::sync::HttpResponse{400,
                                                            {{"content-type", "application/json"}},
                                                            R"({"error":"invalid event"})"};

    const auto payload = epm::sync::response_to_event(response);
    if (payload.empty())
    {
      throw std::runtime_error("Could not serialize Lambda response");
    }
    return LambdaResponse::success(payload, "application/json");
  }

  // -----------------------------------------------------------------------------------------------

  auto handle_invocation(const LambdaRequest& event, epm::sync::DynamoStore& store)
      -> LambdaResponse
  {
    try
    {
      return invoke(event, store);
    }
    catch (const std::exception& error)
    {
      std::fprintf(stderr, "Sync invocation failed: %s\n", error.what());
      return LambdaResponse::failure("Sync request failed", "SyncError");
    }
  }
}

// -------------------------------------------------------------------------------------------------

auto main() -> int
{
  const Aws::SDKOptions options;
  Aws::InitAPI(options);
  int result = 0;

  try
  {
    epm::sync::DynamoStore store;
    aws::lambda_runtime::run_handler([&store](const LambdaRequest& event) -> LambdaResponse
                                     { return handle_invocation(event, store); });
  }

  catch (const std::exception& error)
  {
    std::fprintf(stderr, "Sync server failed: %s\n", error.what());
    result = 1;
  }
  Aws::ShutdownAPI(options);
  return result;
}
