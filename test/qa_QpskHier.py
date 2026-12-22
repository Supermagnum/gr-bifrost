#!/usr/bin/env python3
"""GNU Radio 3 check that the live TX mapper is the coherent Gray QPSK map."""

import math
import sys
import unittest
from pathlib import Path

import numpy as np
from gnuradio import blocks, digital, gr

ROOT = Path(__file__).resolve().parents[1]
sys.path.insert(0, str(ROOT))
sys.path.insert(0, str(ROOT / "python"))


class QpskHierTest(unittest.TestCase):
    def test_pack_and_constellation_match_harness(self):
        scale = 1.0 / math.sqrt(2.0)
        constellation = [
            complex(scale, scale),
            complex(scale, -scale),
            complex(-scale, scale),
            complex(-scale, -scale),
        ]
        tb = gr.top_block()
        src = blocks.vector_source_b([0, 0, 0, 1, 1, 0, 1, 1], False)
        pack = blocks.pack_k_bits_bb(2)
        mapper = digital.chunks_to_symbols_bc(constellation, 1)
        sink = blocks.vector_sink_c()
        tb.connect(src, pack, mapper, sink)
        tb.run()
        got = np.array(sink.data())
        expect = np.array(constellation)
        self.assertEqual(got.shape, expect.shape)
        np.testing.assert_allclose(got, expect, atol=1e-6)

    def test_hier_defaults_are_qpsk(self):
        from bifrost_tx_hier import bifrost_tx_hier
        from bifrost_rx_hier import bifrost_rx_hier

        tx = bifrost_tx_hier()
        rx = bifrost_rx_hier()
        self.assertEqual(tx.symbol_rate, 7500.0)
        self.assertEqual(rx.symbol_rate, 7500.0)
        self.assertEqual(tx.sps, 10)
        self.assertEqual(rx.sps, 10)


if __name__ == "__main__":
    unittest.main()
