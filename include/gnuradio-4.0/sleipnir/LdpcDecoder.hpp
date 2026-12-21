// SPDX-License-Identifier: GPL-3.0-or-later
#ifndef GNURADIO4_SLEIPNIR_LDPCDECODER_HPP
#define GNURADIO4_SLEIPNIR_LDPCDECODER_HPP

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

GR_REGISTER_BLOCK(gnuradio4::sleipnir::LdpcDecoder)

/**
 * LdpcDecoder — message-to-message soft-decision LDPC decoder.
 *
 * Input  (llr_in):   pdu_llrs Tensor<float> of n channel LLRs
 *                    (positive => bit 0). A pdu_bytes tensor is rejected;
 *                    the decoder requires soft inputs.
 * Output (pdu_out):  pdu_bytes Tensor<uint8_t> of k information bits packed MSB first.
 * Output (status_out): decode_ok, iterations.
 *
 * Algorithm: belief-propagation sum-product by default, or min-sum.
 * Default max iterations: 20.
 */
struct LdpcDecoder : gr::Block<LdpcDecoder> {
    using Description = gr::Doc<"Soft-decision LDPC decoder (sum-product or min-sum) using an alist matrix.">;

    gr::MsgPortIn  llr_in{};
    gr::MsgPortOut pdu_out{};
    gr::MsgPortOut status_out{};

    gr::Annotated<std::string, "matrix_file", gr::Doc<"Path to LDPC alist matrix">> matrix_file =
        std::string("ldpc_matrices/ldpc_voice_576_384.alist");
    gr::Annotated<int, "max_iterations", gr::Doc<"Maximum belief-propagation iterations">> max_iterations =
        detail::kLdpcDefaultMaxIterations;
    gr::Annotated<std::string, "algorithm", gr::Doc<"sum_product or min_sum">> algorithm =
        std::string("sum_product");

    GR_MAKE_REFLECTABLE(LdpcDecoder, llr_in, pdu_out, status_out, matrix_file, max_iterations, algorithm);

    detail::LdpcMatrix _mx{};
    bool               _ready{false};
    bool               _last_ok{false};
    int                _last_iters{0};

    void start() noexcept
    {
        try {
            _mx    = detail::loadLdpcMatrixWithGenerator(std::string_view(static_cast<std::string>(matrix_file)));
            _ready = true;
        } catch (...) {
            _ready = false;
        }
    }

    void publishBytes(std::vector<std::uint8_t> payload) noexcept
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

    void publishStatus(bool ok, int iterations) noexcept
    {
        gr::property_map body;
        body[gr::convert_string_domain(std::string_view("decode_ok"))]   = gr::pmt::Value(ok);
        body[gr::convert_string_domain(std::string_view("iterations"))]  = gr::pmt::Value(iterations);
        gr::Message msg;
        msg.cmd  = gr::message::Command::Notify;
        msg.data = std::move(body);
        auto w   = status_out.streamWriter().template reserve<gr::SpanReleasePolicy::ProcessAll>(1UZ);
        w[0]     = std::move(msg);
        w.publish(1UZ);
    }

    void handleLlrPdu(gr::Message msg) noexcept
    {
        if (!_ready) {
            start();
        }
        if (!_ready || !msg.data.has_value()) {
            return;
        }
        const auto& body = msg.data.value();
        const auto  key  = gr::convert_string_domain(std::string_view("pdu_llrs"));
        const auto  it   = body.find(key);
        if (it == body.end()) {
            return;
        }
        const auto* tensor = it->second.get_if<gr::Tensor<float>>();
        if (tensor == nullptr) {
            return;
        }
        const std::string algo = static_cast<std::string>(algorithm);
        const auto alg = (algo == "min_sum") ? detail::LdpcAlgorithm::MinSum : detail::LdpcAlgorithm::SumProduct;
        const auto decoded = detail::ldpcDecodeSoft(
            std::span<const float>(tensor->data(), tensor->size()),
            _mx,
            static_cast<int>(max_iterations),
            alg);
        _last_ok    = decoded.success;
        _last_iters = decoded.iterations;
        publishBytes(decoded.info_bytes);
        publishStatus(decoded.success, decoded.iterations);
    }

    void processMessages(gr::MsgPortIn& /*port*/, gr::Message msg) noexcept { handleLlrPdu(std::move(msg)); }
};

} // namespace gnuradio4::sleipnir

#endif
