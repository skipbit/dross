/**
 * @file ipc.h
 * @brief Places where processes meet, memory they share, and pipes.
 *
 * A place names where one process listens and others connect, and is given
 * to what communicates there:
 * @code
 * #include <dross/ipc.h>
 *
 * int main()
 * {
 *     const dross::ipc::unix_socket place{ dross::path{ std::string{ "/run/user/1000/player.sock" } } };
 *     return place.location().string().empty() ? 1 : 0;
 * }
 * @endcode
 *
 * Places:
 * - unix_socket: a Unix domain socket at a path
 * - grpc_address and grpc_target: an address to listen at and a target to
 *   connect to over gRPC, in the gRPC part, dross::grpc, built when dross is
 *   configured with DROSS_WITH_GRPC on. This header does not include them:
 *   they are in <dross/ipc/grpc/grpc_address.h> and
 *   <dross/ipc/grpc/grpc_target.h>
 *
 * Sharing memory:
 * - shared_memory: memory one process makes and writes under a name, for
 *   what is too large to send
 * - shared_memory_reader: the same memory opened by its name to read, in
 *   another process
 *
 * Carrying bytes:
 * - pipe: a pipe_reader and a pipe_writer, for a process and the children it
 *   starts
 *
 * Carrying messages:
 * - A part that carries messages between processes implements
 *   message_acceptor, message_connector and message_channel, and the
 *   library implements the events they call
 * - The part's place has a listen() that message_listenable_place_type
 *   describes, a connector() that message_connectable_place_type describes,
 *   or both. dross::broadcaster::create() publishes at a place of the first
 *   kind, and dross::listener::create() hears through one of the second
 *
 * Platform support:
 * - Linux and macOS only
 */

#pragma once

#include <dross/ipc/error.h>
#include <dross/ipc/message_acceptor.h>
#include <dross/ipc/message_channel.h>
#include <dross/ipc/message_connector.h>
#include <dross/ipc/message_place.h>
#include <dross/ipc/pipe.h>
#include <dross/ipc/shared_memory.h>
#include <dross/ipc/unix_socket.h>

/**
 * @brief Places where processes meet, memory they share, and pipes.
 *
 * @namespace dross::ipc
 */
