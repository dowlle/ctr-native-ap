#ifndef AP_TRACK_JOBS_H
#define AP_TRACK_JOBS_H

// The background workers that fetch custom track lists and files.
//
// They use TLS, so none may outlive the exit handlers that tear the TLS
// library down. start() owns each thread and shutdown() stops them all: it
// wakes every wait, makes the transport give up and joins the threads.
// The first start() registers shutdown() with atexit, after the TLS library's
// own handler, so it runs first on every normal way out of the game.
//
// Every wait of a worker must watch closing(). Anything that cannot be
// interrupted, such as a system DNS lookup, belongs on a thread that owns all
// it touches and never calls TLS (see ap_custom_track_download.cpp).
//
// Windows holds a runtime lock while exit handlers run, and atexit needs it.
// So a worker must not create a function-local static with a destructor: it
// would wait for the exit that waits for it. kStopLimit ends such a wait, and
// any other surprise, so closing the game never hangs on a worker.

#include <atomic>
#include <chrono>
#include <condition_variable>
#include <cstdlib>
#include <memory>
#include <mutex>
#include <stdexcept>
#include <thread>
#include <utility>
#include <vector>

namespace ap_track_jobs
{
struct Job
{
	std::thread thread;
	std::shared_ptr<std::atomic<bool>> done;
};

struct State
{
	std::mutex mutex;
	std::condition_variable wake;
	std::atomic<bool> closing{false};
	bool registered = false;
	std::vector<Job> jobs;
};

// Never destroyed: a late caller must still find closing() set.
inline State &state()
{
	static State *s = new State();
	return *s;
}

// Set by the transport before main: starts the TLS library, so that its exit
// handler is registered before ours.
inline void (*prepare)() = nullptr;

inline bool closing()
{
	return state().closing.load();
}

// Returns early when the game closes.
inline void wait_seconds(int seconds)
{
	State &s = state();
	std::unique_lock<std::mutex> lock(s.mutex);
	s.wake.wait_for(lock, std::chrono::seconds(seconds), [&s] { return s.closing.load(); });
}

constexpr auto kStopLimit = std::chrono::seconds(2);

inline void shutdown()
{
	State &s = state();
	std::vector<Job> jobs;
	std::unique_lock<std::mutex> lock(s.mutex);
	s.closing.store(true);
	jobs.swap(s.jobs);
	s.wake.notify_all();
	// exit() called on a worker cannot wait for itself.
	const auto self = std::this_thread::get_id();
	s.wake.wait_for(lock, kStopLimit, [&] {
		for (const Job &job : jobs)
			if (!job.done->load() && job.thread.get_id() != self) return false;
		return true;
	});
	lock.unlock();
	for (Job &job : jobs)
	{
		if (job.done->load()) job.thread.join();
		else job.thread.detach();
	}
}

// Throws when no thread can start, also once the game is closing.
template <typename Work, typename... Args>
void start(Work work, Args... args)
{
	State &s = state();
	std::lock_guard<std::mutex> lock(s.mutex);
	if (s.closing.load()) throw std::runtime_error("the game is closing");
	if (!s.registered)
	{
		if (prepare) prepare();
		if (std::atexit(shutdown) != 0) throw std::runtime_error("no exit handler left");
		s.registered = true;
	}
	for (size_t i = 0; i < s.jobs.size();)
	{
		if (!s.jobs[i].done->load()) { i++; continue; }
		s.jobs[i].thread.join();
		std::swap(s.jobs[i], s.jobs.back());
		s.jobs.pop_back();
	}
	s.jobs.reserve(s.jobs.size() + 1);
	auto done = std::make_shared<std::atomic<bool>>(false);
	s.jobs.push_back({std::thread([done, work](auto... values) {
		work(std::move(values)...);
		State &finished = state();
		std::lock_guard<std::mutex> finish(finished.mutex);
		done->store(true);
		finished.wake.notify_all();
	}, std::move(args)...), done});
}
} // namespace ap_track_jobs

#endif
