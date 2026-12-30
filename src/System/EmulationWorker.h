#pragma once

#include <condition_variable>
#include <future>
#include <mutex>
#include <thread>
#include <utility>

namespace R2NES::System
{
    class EmulationWorker
    {
    public:
        EmulationWorker() : thread_([this]
                                    { run(); }) {}

        ~EmulationWorker()
        {
            {
                std::lock_guard lock(mutex_);
                stopping_ = true;
            }
            ready_.notify_one();
            thread_.join();
        }

        // A apresentação usa uma cópia do quadro. Mesmo se ela falhar,
        // aguarde o lote antes de devolver o acesso ao NES à thread principal.
        template <class Advance, class Present>
        void runBatch(Advance advance, Present present)
        {
            auto result = submit(std::packaged_task<void()>(std::move(advance)));
            try
            {
                present();
            }
            catch (...)
            {
                result.wait();
                throw;
            }
            result.get();
        }

    private:
        // A thread principal recolhe o resultado antes de despachar outro lote.
        std::future<void> submit(std::packaged_task<void()> job)
        {
            auto result = job.get_future();
            {
                std::lock_guard lock(mutex_);
                job_ = std::move(job);
            }
            ready_.notify_one();
            return result;
        }

        void run()
        {
            for (;;)
            {
                std::packaged_task<void()> job;
                {
                    std::unique_lock lock(mutex_);
                    ready_.wait(lock, [this]
                                { return stopping_ || job_.valid(); });
                    if (!job_.valid())
                        return;
                    job = std::move(job_);
                }
                job();
            }
        }

        std::mutex mutex_;
        std::condition_variable ready_;
        std::packaged_task<void()> job_;
        bool stopping_ = false;
        std::thread thread_;
    };
}