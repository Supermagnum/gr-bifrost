// SPDX-License-Identifier: GPL-3.0-or-later
#ifndef GNURADIO4_SLEIPNIR_LDPCENCODER_HPP
#define GNURADIO4_SLEIPNIR_LDPCENCODER_HPP

#include <gnuradio-4.0/Block.hpp>
#include <gnuradio-4.0/BlockRegistry.hpp>
#include <gnuradio-4.0/Message.hpp>
#include <gnuradio-4.0/Port.hpp>
#include <gnuradio-4.0/Tensor.hpp>
#include <gnuradio-4.0/annotated.hpp>
#include <gnuradio-4.0/sleipnir/detail/LdpcCodec.hpp>

#include <cstdint>
#include <span>
#include <string>
#include <vector>

namespace gnuradio4::sleipnir {

GR_REGISTER_BLOCK(gnuradio4::sleipnir::LdpcEncoder)

/**
 * LdpcEncoder — message-to-message systematic LDPC encoder.
 *
 * Input  (pdu_in):  pdu_bytes Tensor<uint8_t> of information bytes (k bits).
 * Output (pdu_out): pdu_bytes Tensor<uint8_t> of the packed codeword (n bits).
 *
 * The matrix is loaded from an alist file. Default voice matrix is
 * ldpc_matrices/ldpc_voice_576_384.alist (n=576, k=384).
 */
struct LdpcEncoder : gr::Block<LdpcEncoder> {
    using Description = gr::Doc<"Systematic LDPC encoder using an alist parity-check matrix.">;

    gr::MsgPortIn  pdu_in{};
    gr::MsgPortOut pdu_out{};

    gr::Annotated<std::string, "matrix_file", gr::Doc<"Path to LDPC alist matrix">> matrix_file =
        std::string("ldpc_matrices/ldpc_voice_576_384.alist");

    GR_MAKE_REFLECTABLE(LdpcEncoder, pdu_in, pdu_out, matrix_file);

    detail::LdpcMatrix _mx{};
    bool               _ready{false};

    void start() noexcept
    {
        try {
            _mx    = detail::loadLdpcMatrixWithGenerator(std::string_view(static_cast<std::string>(matrix_file)));
            _ready = true;
        } catch (...) {
            _ready = false;
        }
    }

    void publish(std::vector<std::uint8_t> payload) noexcept
    {
        gr::property_map body;
        body[gr::convert_string_domain(std::string_view("pdu_bytes"))]
            = gr::pmt::Value(gr::Tensor<std::uint8_t>(std::move(payload)));
        gr::Message msg;
        msg.cmd  = gr::message::Command::Notify;
        msg.data = std::move(body);
        auto w   = pdu_out.streamWriter().template reserve<gr::SpanReleasePolicy::ProcessAll>(1UZ);
        w[0]     = std::move(msg);
        w.publish(1UZ);
    }

    void handlePdu(gr::Message msg) noexcept
    {
        if (!_ready) {
            start();
        }
        if (!_ready || !msg.data.has_value()) {
            return;
        }
        const auto& body = msg.data.value();
        const auto  key  = gr::convert_string_domain(std::string_view("pdu_bytes"));
        const auto  it   = body.find(key);
        if (it == body.end()) {
            return;
        }
        const auto* tensor = it->second.get_if<gr::Tensor<std::uint8_t>>();
        if (tensor == nullptr) {
            return;
        }
        try {
            auto coded = detail::ldpcEncodeBytes(std::span<const std::uint8_t>(tensor->data(), tensor->size()), _mx);
            publish(std::move(coded));
        } catch (...) {
        }
    }

    void processMessages(gr::MsgPortIn& /*port*/, gr::Message msg) noexcept { handlePdu(std::move(msg)); }
};

} // namespace gnuradio4::sleipnir

#endif
