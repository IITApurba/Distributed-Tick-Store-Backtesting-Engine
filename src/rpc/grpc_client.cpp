#include <chrono>

#include "rpc.hpp"

namespace ts::rpc {
namespace {

Status from_grpc(const grpc::Status& status) {
    if (status.ok()) return Status::ok();
    if (status.error_code() == grpc::StatusCode::FAILED_PRECONDITION) {
        return Status::precondition(status.error_message());
    }
    return Status::unavailable(status.error_message());
}

void set_deadline(grpc::ClientContext& context) {
    context.set_deadline(std::chrono::system_clock::now() + std::chrono::seconds(10));
}

class GrpcClient final : public cluster::SchedulerClient {
public:
    explicit GrpcClient(const std::string& address)
        : stub_(tickstore::v1::Scheduler::NewStub(
              grpc::CreateChannel(address, grpc::InsecureChannelCredentials()))) {}

    Result<cluster::JobSpec> register_worker(const std::string& worker) override {
        grpc::ClientContext context;
        set_deadline(context);
        context.set_wait_for_ready(true);  // the coordinator pod may still be starting
        tickstore::v1::RegisterRequest request;
        request.set_worker_id(worker);
        tickstore::v1::RegisterReply reply;
        TS_RETURN_IF_ERROR(from_grpc(stub_->Register(&context, request, &reply)));
        const Bytes encoded(reply.job().begin(), reply.job().end());
        cluster::JobSpec job;
        TS_RETURN_IF_ERROR(cluster::parse_job(encoded, job));
        return job;
    }

    Result<cluster::PollResult> request_work(const std::string& worker) override {
        grpc::ClientContext context;
        set_deadline(context);
        tickstore::v1::WorkRequest request;
        request.set_worker_id(worker);
        tickstore::v1::WorkReply reply;
        TS_RETURN_IF_ERROR(from_grpc(stub_->RequestWork(&context, request, &reply)));
        cluster::PollResult result;
        if (reply.state() == tickstore::v1::WorkReply::FINISHED) {
            result.state = cluster::PollState::kFinished;
        } else if (reply.state() == tickstore::v1::WorkReply::ASSIGNED) {
            result.state = cluster::PollState::kAssigned;
            result.assignment.task = {reply.task_id(), reply.symbol(), reply.estimated_rows()};
            result.assignment.epoch = reply.epoch();
            result.assignment.checkpoint.assign(reply.checkpoint().begin(),
                                                reply.checkpoint().end());
        }
        return result;
    }

    Status report_checkpoint(const std::string& worker, std::uint64_t task_id,
                             std::uint64_t epoch, const Bytes& checkpoint) override {
        grpc::ClientContext context;
        set_deadline(context);
        tickstore::v1::CheckpointRequest request;
        request.set_worker_id(worker);
        request.set_task_id(task_id);
        request.set_epoch(epoch);
        request.set_checkpoint(checkpoint.data(), checkpoint.size());
        tickstore::v1::Ack ack;
        return from_grpc(stub_->ReportCheckpoint(&context, request, &ack));
    }

    Status report_result(const std::string& worker, std::uint64_t task_id, std::uint64_t epoch,
                         const backtest::Stats& stats) override {
        grpc::ClientContext context;
        set_deadline(context);
        ByteWriter writer;
        backtest::save_stats(stats, writer);
        tickstore::v1::ResultRequest request;
        request.set_worker_id(worker);
        request.set_task_id(task_id);
        request.set_epoch(epoch);
        request.set_stats(writer.bytes().data(), writer.size());
        tickstore::v1::Ack ack;
        return from_grpc(stub_->ReportResult(&context, request, &ack));
    }

    Status report_failure(const std::string& worker, std::uint64_t task_id, std::uint64_t epoch,
                          const std::string& error) override {
        grpc::ClientContext context;
        set_deadline(context);
        tickstore::v1::FailureRequest request;
        request.set_worker_id(worker);
        request.set_task_id(task_id);
        request.set_epoch(epoch);
        request.set_error(error);
        tickstore::v1::Ack ack;
        return from_grpc(stub_->ReportFailure(&context, request, &ack));
    }

private:
    std::unique_ptr<tickstore::v1::Scheduler::Stub> stub_;
};

}  // namespace

std::unique_ptr<cluster::SchedulerClient> make_grpc_client(const std::string& address) {
    return std::make_unique<GrpcClient>(address);
}

}  // namespace ts::rpc
