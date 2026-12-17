add_library(clio_web)

target_sources(
    clio_web
    PRIVATE
        AdminVerificationStrategy.cpp
        CacheSharingRequest.cpp
        CacheSharingServerHandler.cpp
        dosguard/DOSGuard.cpp
        dosguard/IntervalSweepHandler.cpp
        dosguard/Weights.cpp
        dosguard/WhitelistHandler.cpp
        ng/CacheSharingServerHandler.cpp
        ng/Connection.cpp
        ng/impl/ErrorHandling.cpp
        ng/impl/ConnectionHandler.cpp
        ng/impl/ServerSslContext.cpp
        ng/Request.cpp
        ng/Response.cpp
        ng/Server.cpp
        ng/SubscriptionContext.cpp
        ProxyIpResolver.cpp
        Resolver.cpp
        SubscriptionContext.cpp
)

target_link_libraries(clio_web PUBLIC clio_util clio_rpc rpcspec::rpcspec)
