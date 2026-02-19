#include "rpc.hpp"

namespace ts::rpc {
namespace {

grpc::Status to_grpc(const Status& status) {
    switch (status.code()) {
        case StatusCode::kOk:
            return grpc::Status::OK;
        case StatusCode::kInvalidArgument:
            return {grpc::StatusCode::INVALID_ARGUMENT, status.message()};
        case StatusCode::kNotFound:
            return {grpc::StatusCode::NOT_FOUND, status.message()};
        case StatusCode::kFailedPrecondition:
            return {grpc::StatusCode::FAILED_PRECONDITION, status.message()};
        default:
            return {grpc::StatusCode::INTERNAL, status.to_string()};
    }
}

Bytes to_bytes(const std::string& s) { return Bytes(s.begin(), s.end()); }

}  // namespace

grpc::Status SchedulerService::Register(grpc::ServerContext*,
                                        const tickstore::v1::RegisterRequest* request,
                                        tickstore::v1::RegisterReply* reply) {
    auto job = coordinator_.register_worker(request->worker_id());
    if (!job.is_ok()) return to_grpc(job.status());
    const Bytes encoded = cluster::serialize_job(job.value());
    reply->set_job(encoded.data(), encoded.size());
    return grpc::Status::OK;
}

grpc::Status SchedulerService::RequestWork(grpc::ServerContext*,
                                           const tickstore::v1::WorkRequest* request,
                                           tickstore::v1::WorkReply* reply) {
    auto poll = coordinator_.request_work(request->worker_id());
    if (!poll.is_ok()) return to_grpc(poll.status());
    const auto& result = poll.value();
    switch (result.state) {
        case cluster::PollState::kWait:
            reply->set_state(tickstore::v1::WorkReply::WAIT);
            break;
        case cluster::PollState::kFinished:
            reply->set_state(tickstore::v1::WorkReply::FINISHED);
            break;
        case cluster::PollState::kAssigned: {
            const auto& a = result.assignment;
            reply->set_state(tickstore::v1::WorkReply::ASSIGNED);
            reply->set_task_id(a.task.id);
            reply->set_symbol(a.task.symbol);
            reply->set_estimated_rows(a.task.estimated_rows);
            reply->set_epoch(a.epoch);
            reply->set_checkpoint(a.checkpoint.data(), a.checkpoint.size());
            break;
        }
    }
    return grpc::Status::OK;
}

grpc::Status SchedulerService::ReportCheckpoint(grpc::ServerContext*,
                                                const tickstore::v1::CheckpointRequest* request,
                                                tickstore::v1::Ack*) {
    return to_grpc(coordinator_.report_checkpoint(request->worker_id(), request->task_id(),
                                                  request->epoch(),
                                                  to_bytes(request->checkpoint())));
}

grpc::Status SchedulerService::ReportResult(grpc::ServerContext*,
                                            const tickstore::v1::ResultRequest* request,
                                            tickstore::v1::Ack*) {
    const Bytes encoded = to_bytes(request->stats());
    ByteReader reader(encoded);
    backtest::Stats stats;
    const Status parsed = backtest::load_stats(reader, stats);
    if (!parsed.is_ok()) return to_grpc(parsed);
    return to_grpc(coordinator_.report_result(request->worker_id(), request->task_id(),
                                              request->epoch(), stats));
}

grpc::Status SchedulerService::ReportFailure(grpc::ServerContext*,
                                             const tickstore::v1::FailureRequest* request,
                                             tickstore::v1::Ack*) {
    return to_grpc(coordinator_.report_failure(request->worker_id(), request->task_id(),
                                               request->epoch(), request->error()));
}

}  // namespace ts::rpc
