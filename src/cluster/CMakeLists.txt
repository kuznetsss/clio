add_library(clio_cluster)

target_sources(
    clio_cluster
    PRIVATE
        Backend.cpp
        CacheDonors.cpp
        CacheLoaderDecider.cpp
        CacheSharingState.cpp
        CacheSource.cpp
        ClioNode.cpp
        ClusterCommunicationService.cpp
        Metrics.cpp
        WriterDecider.cpp
        impl/AdvertisedIp.cpp
        impl/FallbackRecoveryTimer.cpp
        impl/ShellCommand.cpp
        impl/Token.cpp
)

target_link_libraries(clio_cluster PRIVATE clio_util clio_data Boost::process)
