#include <TiltedOnlinePCH.h>

#include <Services/RunnerService.h>

#include <Events/UpdateEvent.h>

RunnerService::RunnerService(entt::dispatcher& aDispatcher) noexcept
    : m_dispatcher(aDispatcher)
{
}

void RunnerService::Queue(std::function<void()> aFunctor) noexcept
{
    m_runner.Add(std::move(aFunctor));
}

void RunnerService::OnUpdate(const UpdateEvent& acUpdateEvent) noexcept
{
    // Not Drain(): that one keeps the queue locked while it runs the jobs. A job that put another one in asked for the same lock again,
    // the lock threw "resource deadlock would occur", nothing around here may throw, and the game was gone without a word in any log
    // (somebody fled through a door in a city battle, 27/12 20:00). What a job puts in now runs with the next frame.
    std::vector<std::function<void()>> jobs;
    {
        std::scoped_lock _{m_runner.Lock()};
        std::function<void()> job;
        while (m_runner.UnsafePop(job))
            jobs.push_back(std::move(job));
    }
    for (const auto& cJob : jobs)
        cJob();
}
