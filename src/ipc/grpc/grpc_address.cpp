#include "dross/ipc/grpc/grpc_address.h"

#include "dross/ipc/message_acceptor.h"
#include "dross/type/error.h"
#include "ipc/grpc/grpc_place.h"
#include "misuse.h"

#include <grpcpp/security/server_credentials.h>
#include <memory>
#include <string>
#include <utility>

namespace dross::ipc {

grpc_address::grpc_address(std::string address, std::shared_ptr<grpc::ServerCredentials> credentials)
    : _address{ std::move(address) }
    , _credentials{ std::move(credentials) }
{
    if (! _credentials) {
        stop_for_misuse("grpc_address", "the credentials are null");
    }
}

const std::string& grpc_address::address() const noexcept
{
    return _address;
}

std::expected<std::unique_ptr<message_acceptor>, error> grpc_address::listen(std::shared_ptr<message_acceptor_events> events) const
{
    return grpc_listen_at(_address, _credentials, std::move(events));
}

}  // namespace dross::ipc
