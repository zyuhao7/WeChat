#include "LogicSystem.h"
#include <drogon/drogon.h>
#include <iostream>
#include <memory>
#include <thread>
#include "CServer.h"
#include "ConfigMgr.h"
#include "RedisMgr.h"
#include "ChatServiceImpl.h"
#include "const.h"

using namespace std;

int main()
{
    auto& cfg = ConfigMgr::Inst();
    auto server_name = cfg["SelfServer"]["Name"];
    try
    {
        auto server = CServer::GetInstance();
        // set the login count to 0
        RedisMgr::GetInstance()->HSet(LOGIN_COUNT, server_name, "0");
        Defer defer([server_name]() {
            RedisMgr::GetInstance()->HDel(LOGIN_COUNT, server_name);
            RedisMgr::GetInstance()->Close();
        });

        // define a GrpcServer
        std::string server_address(cfg["SelfServer"]["Host"] + ":" + cfg["SelfServer"]["RPCPort"]);
        ChatServiceImpl service;
        // the kick RPC clears sessions through the server, so wire it up before serving
        service.RegisterServer(server);
        grpc::ServerBuilder builder;
        // listen on the port and add the service
        builder.AddListeningPort(server_address, grpc::InsecureServerCredentials());
        builder.RegisterService(&service);
        // build and start the gRPC server
        std::unique_ptr<grpc::Server> grpc_server(builder.BuildAndStart());
        std::cout << "RPC Server listening on " << server_address << std::endl;

        // start a dedicated thread to run the grpc service
        std::thread grpc_server_thread([&grpc_server]() {
            grpc_server->Wait();
        });

        LogicSystem::GetInstance()->SetServer(server);

        auto port_str = cfg["SelfServer"]["Port"];
        const auto port = static_cast<uint16_t>(std::atoi(port_str.c_str()));
        drogon::app().setClientMaxWebSocketMessageSize(HEAD_TOTAL_LEN + MAX_LENGTH);
        drogon::app().addListener(cfg["SelfServer"]["Host"], port);
        // the loop owns the timer, so start it once Drogon is running
        drogon::app().registerBeginningAdvice([server]() {
            server->StartTimer();
        });
        // SIGINT/SIGTERM are handled by Drogon, which stops the loop and returns here
        drogon::app().run();

        server->StopTimer();
        grpc_server->Shutdown();
        grpc_server_thread.join();
        return 0;
    }
    catch (std::exception& e)
    {
        std::cerr << "Exception: " << e.what() << endl;
    }
}
