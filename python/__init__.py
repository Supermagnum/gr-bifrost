# gr-bifrost Python module

# Export hierarchical blocks for GRC
try:
    from .bifrost_tx_hier import bifrost_tx_hier, make_bifrost_tx_hier
except ImportError:
    # Fallback for direct import
    import sys
    from pathlib import Path
    sys.path.insert(0, str(Path(__file__).parent.parent))
    from python.bifrost_tx_hier import bifrost_tx_hier, make_bifrost_tx_hier

try:
    from .bifrost_rx_hier import bifrost_rx_hier, make_bifrost_rx_hier
except ImportError:
    from python.bifrost_rx_hier import bifrost_rx_hier, make_bifrost_rx_hier

# Export main blocks
try:
    from .bifrost_tx_block import bifrost_tx_block, make_bifrost_tx_block
    from .bifrost_rx_block import bifrost_rx_block, make_bifrost_rx_block
except ImportError:
    from python.bifrost_tx_block import bifrost_tx_block, make_bifrost_tx_block
    from python.bifrost_rx_block import bifrost_rx_block, make_bifrost_rx_block

# Export PDU blocks
try:
    from .bifrost_superframe_assembler import bifrost_superframe_assembler, make_bifrost_superframe_assembler
    from .bifrost_superframe_parser import bifrost_superframe_parser, make_bifrost_superframe_parser
except ImportError:
    from python.bifrost_superframe_assembler import bifrost_superframe_assembler, make_bifrost_superframe_assembler
    from python.bifrost_superframe_parser import bifrost_superframe_parser, make_bifrost_superframe_parser

# Export LDPC encoder/decoder blocks
try:
    from .frame_aware_ldpc import (
        frame_aware_ldpc_encoder, make_frame_aware_ldpc_encoder,
        frame_aware_ldpc_decoder, make_frame_aware_ldpc_decoder
    )
except ImportError:
    from python.frame_aware_ldpc import (
        frame_aware_ldpc_encoder, make_frame_aware_ldpc_encoder,
        frame_aware_ldpc_decoder, make_frame_aware_ldpc_decoder
    )

# Export PTT blocks
try:
    from .ptt_gpio import ptt_gpio, make_ptt_gpio
    from .ptt_serial import ptt_serial, make_ptt_serial
    from .ptt_vox import ptt_vox, make_ptt_vox
    from .ptt_network import ptt_network, make_ptt_network
except ImportError:
    from python.ptt_gpio import ptt_gpio, make_ptt_gpio
    from python.ptt_serial import ptt_serial, make_ptt_serial
    from python.ptt_vox import ptt_vox, make_ptt_vox
    from python.ptt_network import ptt_network, make_ptt_network

# Export ZMQ helpers
try:
    from .zmq_status_output import zmq_status_output, make_zmq_status_output
except ImportError:
    from python.zmq_status_output import zmq_status_output, make_zmq_status_output

# Export crypto modules (for direct access)
try:
    from . import crypto_integration
    from . import crypto_helpers
except ImportError:
    import sys
    from pathlib import Path
    sys.path.insert(0, str(Path(__file__).parent.parent))
    from python import crypto_integration
    from python import crypto_helpers

__all__ = [
    # Hierarchical blocks
    'bifrost_tx_hier',
    'make_bifrost_tx_hier',
    'bifrost_rx_hier',
    'make_bifrost_rx_hier',
    # Main blocks
    'bifrost_tx_block',
    'make_bifrost_tx_block',
    'bifrost_rx_block',
    'make_bifrost_rx_block',
    # PDU blocks
    'bifrost_superframe_assembler',
    'make_bifrost_superframe_assembler',
    'bifrost_superframe_parser',
    'make_bifrost_superframe_parser',
    # LDPC encoder/decoder blocks
    'frame_aware_ldpc_encoder',
    'make_frame_aware_ldpc_encoder',
    'frame_aware_ldpc_decoder',
    'make_frame_aware_ldpc_decoder',
    # PTT blocks
    'ptt_gpio',
    'make_ptt_gpio',
    'ptt_serial',
    'make_ptt_serial',
    'ptt_vox',
    'make_ptt_vox',
    'ptt_network',
    'make_ptt_network',
    # ZMQ helpers
    'zmq_status_output',
    'make_zmq_status_output',
    # Crypto modules
    'crypto_integration',
    'crypto_helpers',
]
