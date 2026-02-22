// tsnode: one binary, run as "coordinator" or "worker".
#include <unistd.h>

#include <cstdio>
#include <iostream>
#include <thread>

#include "rpc.hpp"
#include "tickstore/cluster/worker.hpp"
#include "tickstore/common/args.hpp"
#include "tickstore/common/logging.hpp"

namespace {

using namespace ts;

Status run_coordinator(const Args& args, const storage::Catalog& catalog) {
    cluster::JobSpec job;
    job.config.strategy = args.get("strategy", "momentum");
    job.symbols = args.get_list("symbols");
    job.dataset_hash = catalog.dataset_hash();
    cluster::CoordinatorConfig config;
    config.checkpoint_dir = args.get("checkpoint-dir");
    cluster::Coordinator coordinator(job, cluster::plan_tasks(catalog, job), config);

    const std::string address = args.get("listen", "0.0.0.0:50051");
    rpc::SchedulerService service(coordinator);
    grpc::ServerBuilder builder;
    builder.AddListeningPort(address, grpc::InsecureServerCredentials());
    builder.RegisterService(&service);
    auto server = builder.BuildAndStart();
    if (!server) return Status::io("cannot listen on " + address);
    TS_LOG(Info) << "coordinator listening on " << address;

    while (!coordinator.finished()) {
        std::this_thread::sleep_for(std::chrono::seconds(1));
        coordinator.expire_leases();
    }
    // Give idle workers time to learn the job is over before shutting down.
    std::this_thread::sleep_for(std::chrono::seconds(args.get_int("linger-s", 5)));
    server->Shutdown();
    TS_ASSIGN_OR_RETURN(const auto report, coordinator.report());
    std::cout << backtest::to_text(report);
    return Status::ok();
}

Status run_worker(const Args& args, const storage::Catalog& catalog) {
    char host[256] = "worker";
    ::gethostname(host, sizeof(host) - 1);
    cluster::WorkerConfig config;
    config.id = args.get("id", std::string(host) + "-" + std::to_string(::getpid()));
    auto client = rpc::make_grpc_client(args.get("coordinator", "localhost:50051"));
    cluster::Worker worker(catalog, *client, config);
    TS_RETURN_IF_ERROR(worker.run());
    TS_LOG(Info) << "completed " << worker.stats().tasks_completed << " task(s)";
    return Status::ok();
}

Status run(const std::string& role, const Args& args) {
    TS_ASSIGN_OR_RETURN(const std::string root, args.require("data"));
    storage::ReaderOptions options;
    options.direct_io = !args.has("buffered");
    TS_ASSIGN_OR_RETURN(const auto catalog, storage::Catalog::open(root, options));
    if (role == "coordinator") return run_coordinator(args, catalog);
    if (role == "worker") return run_worker(args, catalog);
    return Status::invalid("role must be coordinator or worker");
}

}  // namespace

int main(int argc, char** argv) {
    if (argc < 2) {
        std::fputs("usage: tsnode coordinator|worker --data DIR [flags]\n", stderr);
        return 2;
    }
    const ts::Status status = run(argv[1], ts::Args::parse(argc, argv, 2));
    if (!status.is_ok()) {
        std::fprintf(stderr, "tsnode: %s\n", status.to_string().c_str());
        return 1;
    }
    return 0;
}
