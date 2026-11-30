//
// test_Fence.cpp - D3D12Queue が持つ専用 Fence の値管理・完了待ち
//
#include "TestCommon.hpp"
#include <chrono>
#include <future>

using namespace D3D12CoreLib;

TEST(Fence, SignalIncrementsAndCompletes) {
    REQUIRE_CORE(core);
    D3D12Queue& q = core->DirectQueue();

    UINT64 a = q.Signal();
    UINT64 b = q.Signal();
    CHECK(b > a);

    q.WaitForFenceValue(b);
    CHECK(q.Fence().IsCompleted(b));
    CHECK(q.Fence().GetCompletedValue() >= b);
}

TEST(Fence, WaitIdleFlushes) {
    REQUIRE_CORE(core);
    D3D12Queue& q = core->DirectQueue();
    UINT64 before = q.Signal();
    q.WaitIdle();
    CHECK(q.Fence().GetCompletedValue() >= before);
}

TEST(Fence, LegacyGpuWaitSignatureRemainsUnique) {
    using LegacyGpuWait = void (D3D12Queue::*)(ID3D12Fence*, UINT64);
    LegacyGpuWait legacyGpuWait = &D3D12Queue::GpuWait;
    CHECK(legacyGpuWait != nullptr);
}

TEST(Fence, SyncPointSignalsAndCpuWaits) {
    REQUIRE_CORE(core);
    D3D12Queue& q = core->DirectQueue();

    D3D12QueueSyncPoint point = q.SignalPoint();
    CHECK(point.IsValid());
    CHECK(point.GetFence() != nullptr);
    CHECK(point.GetValue() != 0);

    q.CpuWaitPoint(point);
    CHECK(point.GetFence()->GetCompletedValue() >= point.GetValue());
}

TEST(Fence, SyncPointCrossQueueGpuWait) {
    REQUIRE_CORE(core);

    D3D12Queue& producer = core->DirectQueue();
    D3D12Queue& consumer = core->CopyQueue();

    const D3D12QueueSyncPoint produced = producer.SignalPoint();
    consumer.GpuWaitPoint(produced);

    const D3D12QueueSyncPoint consumed = consumer.SignalPoint();
    consumer.CpuWaitPoint(consumed);

    CHECK(consumed.GetFence()->GetCompletedValue() >= consumed.GetValue());
}

TEST(Fence, SyncPointRejectsInvalidValue) {
    REQUIRE_CORE(core);
    D3D12QueueSyncPoint invalid;

    CHECK_THROWS(core->DirectQueue().GpuWaitPoint(invalid));
    CHECK_THROWS(core->DirectQueue().CpuWaitPoint(invalid));
}


TEST(Fence, ConcurrentWaitsObserveTheirOwnThresholds) {
    using namespace std::chrono_literals;
    REQUIRE_CORE(core);
    D3D12Fence fence;
    fence.Initialize(core->GetDevice());

    std::promise<void> highStarted;
    auto high = std::async(std::launch::async, [&] {
        highStarted.set_value();
        fence.Wait(2);
        return fence.GetCompletedValue();
    });
    highStarted.get_future().wait();
    std::promise<void> lowStarted;
    auto low = std::async(std::launch::async, [&] {
        lowStarted.set_value();
        fence.Wait(1);
        return fence.GetCompletedValue();
    });

    lowStarted.get_future().wait();
    // Advance the timeline in two stages so an early return for 2 is visible.
    D3D12CORE_THROW_IF_FAILED(fence.Get()->Signal(1));
    const auto lowAfterFirst = low.wait_for(5s);
    const auto highAfterFirst = high.wait_for(20ms);
    D3D12CORE_THROW_IF_FAILED(fence.Get()->Signal(2));
    CHECK(lowAfterFirst == std::future_status::ready);
    CHECK(highAfterFirst == std::future_status::timeout);
    CHECK(low.get() == 1);
    CHECK(high.get() == 2);
}

TEST(Fence, ConcurrentQueueUsersCompleteTheirOwnSignals) {
    REQUIRE_CORE(core);
    auto& queue = core->DirectQueue();
    std::promise<void> start;
    auto ready = start.get_future().share();
    auto submit = [&] {
        ready.wait();
        UINT64 previous = 0;
        for (int iteration = 0; iteration < 512; ++iteration) {
            const UINT64 value = queue.Signal();
            queue.WaitForFenceValue(value);
            if (value <= previous || queue.Fence().GetCompletedValue() < value) return false;
            previous = value;
        }
        return true;
    };
    auto first = std::async(std::launch::async, submit);
    auto second = std::async(std::launch::async, submit);
    start.set_value();
    CHECK(first.get());
    CHECK(second.get());
}
