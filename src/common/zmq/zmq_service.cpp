#include "zmq/zmq_service.h"

#include "log/log.h"
#include "zmq/dealer_endpoint.h"
#include "zmq/endpoint.h"
#include "zmq/router_endpoint.h"

#include <zmq/zmq.hpp>

#include <atomic>
#include <chrono>
#include <concurrentqueue.h>
#include <mutex>
#include <new>
#include <stdexcept>
#include <thread>
#include <utility>
#include <vector>

namespace bahamut::ipc
{
namespace
{

constexpr long kPollTimeoutMs = 10;

}

class ZmqService::Impl
{
public:
    explicit Impl(common::IpcPolicy policy, std::string threadName, IpcTransport::SendOperation send, IpcTransport::Clock clock, std::function<void(SendResult)> observer)
    : threadName_(std::move(threadName))
    , policy_(policy)
    , budget_(std::make_shared<IpcBudget>(policy))
    , send_(std::move(send))
    , clock_(clock ? std::move(clock) : IpcTransport::Clock{ IpcTransport::NowMillis })
    , observer_(std::move(observer))
    , thread_(
          [this]()
          {
              Run();
          })
    {
    }

    ~Impl()
    {
        Stop();
    }

    Channel RegisterRouter(const std::string& endpoint, const std::vector<Ipp>& peers)
    {
        auto transport = std::make_shared<IpcTransport>(policy_, true, budget_, clock_);
        for (const auto& peer : peers)
        {
            transport->ConfigurePeer(peer);
        }
        auto owned = std::make_unique<RouterEndpoint>(endpoint, transport);
        owned->SetStopFlag(&stop_);
        owned->SetSendOperation(send_);
        owned->SetSendObserver(observer_);
        EnqueueRegistration(std::move(owned));
        return Channel{ *transport };
    }

    Channel RegisterDealer(const std::string& endpoint, std::uint64_t routingId, const Ipp& peer)
    {
        auto transport = std::make_shared<IpcTransport>(policy_, false, budget_, clock_);
        transport->ConfigurePeer(peer);
        auto owned = std::make_unique<DealerEndpoint>(endpoint, routingId, peer, transport);
        owned->SetStopFlag(&stop_);
        owned->SetSendOperation(send_);
        owned->SetSendObserver(observer_);
        EnqueueRegistration(std::move(owned));
        return Channel{ *transport };
    }

    void Stop() noexcept
    {
        stop_.store(true, std::memory_order_relaxed);
        // Serialize concurrent Stop and destructor joins.
        const std::lock_guard<std::mutex> guard(joinMutex_);
        if (thread_.joinable())
        {
            thread_.join();
        }
    }

    bool WaitForOpenEndpoints(std::chrono::milliseconds timeout)
    {
        const auto deadline = std::chrono::steady_clock::now() + timeout;
        while (std::chrono::steady_clock::now() < deadline)
        {
            const std::uint32_t settled = openedCount_.load(std::memory_order_acquire) +
                                          failedCount_.load(std::memory_order_acquire);
            if (settled >= registeredCount_.load(std::memory_order_acquire))
            {
                return failedCount_.load(std::memory_order_acquire) == 0;
            }
            std::this_thread::sleep_for(std::chrono::milliseconds(5));
        }
        return false;
    }

private:
    void EnqueueRegistration(std::unique_ptr<ZmqEndpoint> endpoint)
    {
        const std::lock_guard lock(joinMutex_);
        if (stop_.load(std::memory_order_relaxed))
        {
            throw std::logic_error("Cannot register an IPC endpoint after stop");
        }
        registeredCount_.fetch_add(1, std::memory_order_release);
        if (!pendingRegistrations_.enqueue(std::move(endpoint)))
        {
            registeredCount_.fetch_sub(1, std::memory_order_release);
            throw std::bad_alloc{};
        }
    }

    bool DrainPending(std::vector<std::unique_ptr<ZmqEndpoint>>& endpoints)
    {
        bool added = false;

        std::unique_ptr<ZmqEndpoint> endpoint;
        for (std::size_t count = 0; count < IpcTransport::kBatchOperations && !stop_.load(std::memory_order_relaxed) &&
                                    pendingRegistrations_.try_dequeue(endpoint);
             ++count)
        {
            if (endpoint->Open(context_))
            {
                openedCount_.fetch_add(1, std::memory_order_release);
            }
            else
            {
                failedCount_.fetch_add(1, std::memory_order_release);
            }
            endpoints.push_back(std::move(endpoint));
            added = true;
        }

        return added;
    }

    void Run()
    {
        std::vector<std::unique_ptr<ZmqEndpoint>> endpoints;

        std::vector<zmq_pollitem_t> items;
        std::vector<ZmqEndpoint*>   polled;

        try
        {
            while (!stop_.load(std::memory_order_relaxed))
            {
                DrainPending(endpoints);

                if (stop_.load(std::memory_order_relaxed))
                {
                    break;
                }

                {
                    items.clear();
                    polled.clear();
                    for (auto& ep : endpoints)
                    {
                        ep->ReopenIfRequested(context_);
                        if (ep->Opened())
                        {
                            items.push_back(zmq_pollitem_t{ ep->SocketHandle(), 0, ZMQ_POLLIN, 0 });
                            polled.push_back(ep.get());
                        }
                    }
                }

                zmq_pollitem_t* pollItems = items.empty() ? nullptr : items.data();

                const int rc = zmq_poll(pollItems, static_cast<int>(items.size()), kPollTimeoutMs);
                if (rc < 0)
                {
                    if (zmq_errno() == ETERM)
                    {
                        break;
                    }
                    ShowErrorFmt("ZmqService '{}' poll error: {}", threadName_, zmq_strerror(zmq_errno()));
                    continue;
                }

                for (std::size_t i = 0; i < polled.size(); ++i)
                {
                    try
                    {
                        if (!polled[i]->Opened())
                        {
                            continue;
                        }
                        if (items[i].revents & ZMQ_POLLIN)
                        {
                            polled[i]->OnReadable();
                        }

                        if (polled[i]->Opened())
                        {
                            polled[i]->FlushOutbound(clock_());
                        }
                    }
                    catch (const zmq::error_t& e)
                    {
                        if (e.num() == ETERM)
                        {
                            stop_.store(true, std::memory_order_relaxed);
                            break;
                        }
                        ShowErrorFmt("ZmqService '{}' endpoint error: {}", threadName_, e.what());
                        if (auto* transport = polled[i]->Transport())
                        {
                            transport->Stop(IpcFaultReason::SocketFailure);
                        }
                        polled[i]->Close();
                    }
                    catch (const std::exception& e)
                    {
                        // One endpoint failure must not stop the process-wide service.
                        ShowErrorFmt("ZmqService '{}' endpoint error: {}", threadName_, e.what());
                        if (auto* transport = polled[i]->Transport())
                        {
                            transport->Stop(IpcFaultReason::SocketFailure);
                        }
                        polled[i]->Close();
                    }
                }
            }
        }
        catch (const std::exception& e)
        {
            ShowErrorFmt("ZmqService '{}' I/O thread error: {}", threadName_, e.what());
        }
        catch (...)
        {
            ShowErrorFmt("ZmqService '{}' I/O thread error: unknown exception", threadName_);
        }

        // Discard retained work on the socket owner; shutdown never waits for delivery.
        for (auto& ep : endpoints)
        {
            ep->Close();
        }
        std::unique_ptr<ZmqEndpoint> pending;
        while (pendingRegistrations_.try_dequeue(pending))
        {
            pending->Close();
            // Keep channel storage alive until service destruction, even if never opened.
            endpoints.push_back(std::move(pending));
        }
        closedEndpoints_ = std::move(endpoints);
    }

    std::string                     threadName_;
    common::IpcPolicy               policy_;
    std::shared_ptr<IpcBudget>      budget_;
    IpcTransport::SendOperation     send_;
    IpcTransport::Clock             clock_;
    std::function<void(SendResult)> observer_;
    zmq::context_t                  context_{ 1 };
    std::atomic<bool>               stop_{ false };
    std::mutex                      joinMutex_;

    std::atomic<std::uint32_t> registeredCount_{ 0 };
    std::atomic<std::uint32_t> openedCount_{ 0 };
    std::atomic<std::uint32_t> failedCount_{ 0 };

    moodycamel::ConcurrentQueue<std::unique_ptr<ZmqEndpoint>> pendingRegistrations_;
    std::vector<std::unique_ptr<ZmqEndpoint>>                 closedEndpoints_;

    // Construct last because Run reads every member above.
    std::jthread thread_;
};

ZmqService::ZmqService(std::string threadName)
: ZmqService(common::IpcPolicy{}, std::move(threadName))
{
}

ZmqService::ZmqService(common::IpcPolicy policy, std::string threadName, IpcTransport::SendOperation send, IpcTransport::Clock clock, std::function<void(SendResult)> observer)
{
    if (!common::IsValidIpcPolicy(policy))
    {
        throw std::invalid_argument("Invalid IPC policy");
    }
    impl_ = std::make_unique<Impl>(policy, std::move(threadName), std::move(send), std::move(clock), std::move(observer));
}

ZmqService::~ZmqService() = default;

Channel ZmqService::RegisterRouter(const std::string& endpoint, const std::vector<Ipp>& configuredPeers)
{
    return impl_->RegisterRouter(endpoint, configuredPeers);
}

Channel ZmqService::RegisterDealer(const std::string& endpoint, std::uint64_t routingId, const Ipp& peer)
{
    return impl_->RegisterDealer(endpoint, routingId, peer);
}

bool ZmqService::WaitForOpenEndpoints(std::chrono::milliseconds timeout)
{
    return impl_->WaitForOpenEndpoints(timeout);
}

void ZmqService::Stop() noexcept
{
    impl_->Stop();
}

} // namespace bahamut::ipc
