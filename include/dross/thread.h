/**
 * @file thread.h
 * @brief Thread module: running a loop on a thread and handing it work.
 *
 * The standard library starts a thread and waits for it to finish. This
 * module covers what happens in between: a thread keeps a loop, other
 * threads hand that loop a task, and the loop runs it. Two things follow
 * from that and are the point of the module:
 *
 * - work can be aimed at a particular thread, rather than at whichever
 *   worker happens to be free
 * - a callback can be sent back to the thread the work came from
 *
 * operation_queue covers the other case, work for whichever of its
 * workers is free, up to a set number of them. Its workers keep a loop too,
 * so the way back works from them as well. Where the caller would rather
 * wait for what the work returns than have it sent back, enqueue() hands
 * back an operation_result to wait on and read. operation_queue::main()
 * runs its tasks on the main thread instead, one at a time, on the main
 * thread's loop, and operation_queue::current() names the queue the calling
 * thread runs tasks for.
 *
 * Usage:
 * @code
 * #include <dross/thread.h>
 * #include <thread>
 * #include <tuple>
 *
 * int expensive_work();
 * void show(int answer);
 *
 * // The main thread's loop, taken on the main thread and handed to a worker.
 * dross::runloop main_loop = dross::runloop::main();
 *
 * std::thread worker{[main_loop]() mutable {
 *     auto answer = expensive_work();
 *     // Back on the main thread, not on this one.
 *     std::ignore = main_loop.perform([answer]() { show(answer); });
 * }};
 *
 * dross::runloop::main().run();  // until something calls quit()
 * worker.join();
 * @endcode
 *
 * Identity and lifetime:
 * - A runloop is a handle. Copying one gives another handle to the same
 *   loop, and operator== asks whether two handles name the same loop
 * - One thread has one loop. It is reached through runloop::current(), or
 *   through runloop::main() for the main thread's, and is never constructed
 *   directly
 * - dross::thread starts and names a thread, with the same handle
 *   semantics; a thread dross did not start, such as the process's own, is
 *   named through thread::main() and thread::current()
 * - dross::timer installs a callback on a loop, firing it once or on an
 *   interval; it is the same kind of handle again, and a timer runs only
 *   while a handle to it remains
 * - dross::io_source watches a file descriptor on a loop, calling a callback
 *   while it can be read or written. It is the same kind of handle as a
 *   timer, and closes the descriptor when it was given as a
 *   dross::file_descriptor
 * - dross::operation_queue is the same kind of handle; the last one going
 *   stops the queue accepting tasks, and its workers end once they have run
 *   what is left. The main queue never stops
 *
 * Errors:
 * - perform() returns no id when the task cannot be queued, which the
 *   caller can act on
 * - A timer factory call that cannot install, because loop has already
 *   finished, returns a handle that is already invalid rather than failing
 *   outright
 * - io_source::watch() returns an error when the descriptor is not watched,
 *   because loop has already finished, watches it already, or the system
 *   refuses it
 * - operation_result::get_as() returns an error of operation_errc, rather
 *   than a value, for a result that is not finished, was cancelled, or is
 *   not of the type asked for
 * - A task, whether given to perform() or to an operation_queue, and the
 *   callback of a timer or an io_source let no exception out. One that does is a misuse: a
 *   line goes to standard error, with what() for a std::exception, and the
 *   program stops
 * - An empty task, body or callback, a null function pointer or an empty
 *   std::function, is a misuse too, and stops the program in the call it is
 *   given to. So is a priority operation_priority does not name, or a
 *   result from another queue to run after, given to
 *   operation_queue::enqueue()
 * - A task that calls pthread_exit(), or runs on a thread that is
 *   cancelled, is not supported, and stops the program the same way. A
 *   dross::thread ends by quit(), or when its body returns
 *
 * Platform support:
 * - Linux and macOS only
 */

#pragma once

#include <dross/thread/io_source.h>
#include <dross/thread/operation.h>
#include <dross/thread/operation_queue.h>
#include <dross/thread/runloop.h>
#include <dross/thread/thread.h>
#include <dross/thread/timer.h>

/**
 * @brief Threading namespace members live directly in dross.
 *
 * The thread module adds runloop, thread, timer, io_source, operation_queue
 * and operation_result to the dross namespace, alongside the type and platform
 * layers, rather than a namespace of its own.
 */
