#pragma once
// gRPC bindings for the scheduler; built only with TICKSTORE_WITH_GRPC.
#include <grpcpp/grpcpp.h>

#include <memory>
#include <string>

#include "scheduler.grpc.pb.h"
#include "tickstore/cluster/coordinator.hpp"

namespace ts::rpc {

class SchedulerService final : public tickstore::v1::Scheduler::Service {
public:
    explicit SchedulerService(cluster::Coordinator& coordinator) : coordinator_(coordinator) {}

    grpc::Status Register(grpc::ServerContext*, const tickstore::v1::RegisterRequest* request,
                          tickstore::v1::RegisterReply* reply) override;
    grpc::Status RequestWork(grpc::ServerContext*, const tickstore::v1::WorkRequest* request,
                             tickstore::v1::WorkReply* reply) override;
    grpc::Status ReportCheckpoint(grpc::ServerContext*,
                                  const tickstore::v1::CheckpointRequest* request,
                                  tickstore::v1::Ack*) override;
    grpc::Status ReportResult(grpc::ServerContext*, const tickstore::v1::ResultRequest* request,
                              tickstore::v1::Ack*) override;
    grpc::Status ReportFailure(grpc::ServerContext*, const tickstore::v1::FailureRequest* request,
                               tickstore::v1::Ack*) override;

private:
    cluster::Coordinator& coordinator_;
};

std::unique_ptr<cluster::SchedulerClient> make_grpc_client(const std::string& address);

}  // namespace ts::rpc
