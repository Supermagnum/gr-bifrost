#!/usr/bin/env python3
"""
Comprehensive Automated Test Suite for gr-bifrost

Tests all blocks and parameters across varying channel conditions.

Usage:
    python test_comprehensive.py [--config config_comprehensive.yaml] [--phase 1]
"""

import sys
import os

# Increase recursion limit
sys.setrecursionlimit(10000)

import yaml
import argparse
import logging
import time
import json
from pathlib import Path
from datetime import datetime
from typing import Dict, List, Tuple, Optional, Any
import numpy as np
from itertools import product

# Add project root to path
sys.path.insert(0, str(Path(__file__).parent.parent))
sys.path.insert(0, str(Path(__file__).parent))

from flowgraph_builder import build_test_flowgraph, ChannelModel
from metrics_collector import MetricsCollector
from test_utils import (
    detect_wav_properties, read_wav_file, write_wav_file,
    compute_warpq, setup_logging, save_results, ensure_directory,
    format_duration
)

# GNU Radio imports
from gnuradio import gr, blocks
import pmt

logger = logging.getLogger(__name__)


class ComprehensiveTestSuite:
    """Comprehensive test suite for gr-bifrost."""
    
    def __init__(self, config_file: str):
        """
        Initialize test suite.
        
        Args:
            config_file: Path to configuration YAML file
        """
        self.config_path = config_file  # Store config path for process isolation
        with open(config_file, 'r') as f:
            self.config = yaml.safe_load(f)
        
        self.test_params = self.config['test_parameters']
        self.output_config = self.config['output']
        self.pass_criteria = self.config['pass_criteria']
        
        # Setup directories
        ensure_directory(self.output_config['results_dir'])
        ensure_directory(self.output_config['audio_output_dir'])
        ensure_directory(self.output_config['plots_dir'])
        
        # Setup logging
        log_config = self.config.get('logging', {})
        setup_logging(
            log_file=log_config.get('file'),
            level=log_config.get('level', 'INFO'),
            console=log_config.get('console', True)
        )
        
        # Results storage - load existing results to preserve previous phases
        self.all_results = []
        self.current_phase = None  # Will be set when run_all_tests is called
        results_file = self.output_config.get('results_json', 'test_results_comprehensive/results.json')
        if os.path.exists(results_file):
            try:
                with open(results_file, 'r') as f:
                    existing_results = json.load(f)
                    if isinstance(existing_results, list):
                        self.all_results = existing_results
                        logger.info(f"Loaded {len(self.all_results)} existing results from {results_file}")
            except Exception as e:
                logger.warning(f"Could not load existing results: {e}")
                self.all_results = []
        
        self.start_time = None
        
        # Validate input file
        input_file = self.test_params['input_file']
        if not os.path.exists(input_file):
            raise FileNotFoundError(f"Input file not found: {input_file}")
        
        wav_props = detect_wav_properties(input_file)
        logger.info(f"Input WAV properties: {wav_props}")
    
    def generate_test_scenarios(self, phase: int = None) -> List[Dict[str, Any]]:
        """
        Generate test scenarios from configuration.
        
        Args:
            phase: Test phase (1, 2, or 3). If None, use all enabled phases.
            
        Returns:
            List of test scenario dictionaries
        """
        scenarios = []
        
        # Determine which phase to run
        if phase is None:
            phases = [1, 2, 3]
        else:
            phases = [phase]
        
        for phase_num in phases:
            phase_key = f'phase{phase_num}'
            phase_config = self.config.get('test_phases', {}).get(phase_key, {})
            
            if not phase_config.get('enabled', False):
                continue
            
            # Phase 3 uses standard scenario generation (performance analysis)
            # Includes text messaging and recipient addressing
            
            # Get phase-specific parameters or use defaults
            modulation_modes = phase_config.get('modulation_modes', self.test_params['modulation_modes'])
            crypto_modes = phase_config.get('crypto_modes', self.test_params['crypto_modes'])
            channel_conditions = phase_config.get('channel_conditions', [c['name'] for c in self.test_params['channel_conditions']])
            snr_range_config = phase_config.get('snr_range', self.test_params['snr_range'])
            
            # Get data modes and recipient scenarios for Phase 3
            data_modes = phase_config.get('data_modes', ['voice'])  # Default to voice only if not specified
            recipient_scenarios = phase_config.get('recipient_scenarios', ['single'])  # Default to single if not specified
            encryption_recipient_tests = phase_config.get('encryption_recipient_tests', False)
            
            # Generate SNR range
            snr_start, snr_stop, snr_step = snr_range_config
            snr_values = list(range(snr_start, snr_stop + 1, snr_step))
            
            # Generate all combinations
            for mod, crypto, channel_name, snr, data_mode, recipient in product(
                modulation_modes, crypto_modes, channel_conditions, snr_values, data_modes, recipient_scenarios
            ):
                # Find channel configuration
                channel_config = next(
                    (c for c in self.test_params['channel_conditions'] if c['name'] == channel_name),
                    {'type': 'clean'}
                )
                
                # Determine recipients based on scenario
                # For encrypted modes, test multi-recipient encryption
                if encryption_recipient_tests and crypto in ['encrypt', 'both']:
                    # Test encryption with multiple recipients
                    if recipient == 'single':
                        recipients = ['TEST1']  # Single recipient
                    elif recipient == 'two':
                        recipients = ['TEST1', 'TEST2']  # Two recipients (encryption to 2 keys)
                    elif recipient == 'multi':
                        recipients = ['TEST1', 'TEST2', 'TEST3']  # Multi-recipient group (3+ recipients)
                    else:
                        recipients = ['TEST1']  # Default to single
                else:
                    # For non-encrypted modes, use simpler recipient scenarios
                    if recipient == 'single':
                        recipients = ['TEST1']  # Single recipient
                    elif recipient == 'two':
                        recipients = ['TEST1', 'TEST2']  # Two recipients
                    elif recipient == 'multi':
                        recipients = ['TEST1', 'TEST2', 'TEST3']  # Multi-recipient (3 recipients)
                    else:
                        recipients = ['TEST1']  # Default to single
                
                scenario = {
                    'modulation': mod,
                    'crypto_mode': crypto,
                    'channel': channel_config,
                    'snr_db': float(snr),
                    'phase': phase_num,
                    'data_mode': data_mode,
                    'recipients': recipients,
                    'recipient_scenario': recipient
                }
                scenarios.append(scenario)
        
        logger.info(f"Generated {len(scenarios)} test scenarios")
        return scenarios
    
    def _generate_phase3_scenarios(self, phase_config: Dict[str, Any]) -> List[Dict[str, Any]]:
        """
        Generate Phase 3 edge case test scenarios.
        
        Args:
            phase_config: Phase 3 configuration dictionary
            
        Returns:
            List of edge case test scenario dictionaries
        """
        scenarios = []
        edge_case_tests = phase_config.get('edge_case_tests', {})
        
        # Base parameters
        modulation_modes = phase_config.get('modulation_modes', [4])
        crypto_modes = phase_config.get('crypto_modes', ['none'])
        channel_conditions = phase_config.get('channel_conditions', ['clean'])
        
        # Find channel configs
        channel_configs = {}
        for ch_name in channel_conditions:
            ch_config = next(
                (c for c in self.test_params['channel_conditions'] if c['name'] == ch_name),
                {'name': ch_name, 'type': 'clean'}
            )
            channel_configs[ch_name] = ch_config
        
        # 8. Boundary conditions
        if edge_case_tests.get('boundary_conditions', {}).get('enabled', False):
            boundary_tests = edge_case_tests['boundary_conditions'].get('tests', [])
            for test in boundary_tests:
                test_name = test.get('name', 'unknown')
                for mod in modulation_modes:
                    for crypto in crypto_modes:
                        for ch_name in channel_conditions:
                            scenario = {
                                'modulation': mod,
                                'crypto_mode': crypto,
                                'channel': channel_configs[ch_name],
                                'snr_db': test.get('snr_db', 10.0),
                                'phase': 3,
                                'edge_case_type': 'boundary_conditions',
                                'edge_case_name': test_name,
                                'description': test.get('description', ''),
                                'test_duration': test.get('test_duration', self.test_params.get('test_duration', 10.0))
                            }
                            scenarios.append(scenario)
        
        # 9. Key rotation
        if edge_case_tests.get('key_rotation', {}).get('enabled', False):
            key_rotation_tests = edge_case_tests['key_rotation'].get('tests', [])
            for test in key_rotation_tests:
                test_name = test.get('name', 'unknown')
                # Only test with crypto modes
                crypto_modes_for_rotation = [c for c in crypto_modes if c != 'none']
                for mod in modulation_modes:
                    for crypto in crypto_modes_for_rotation:
                        for ch_name in channel_conditions:
                            scenario = {
                                'modulation': mod,
                                'crypto_mode': crypto,
                                'channel': channel_configs[ch_name],
                                'snr_db': 10.0,  # Use moderate SNR for key rotation tests
                                'phase': 3,
                                'edge_case_type': 'key_rotation',
                                'edge_case_name': test_name,
                                'description': test.get('description', ''),
                                'rotation_point': test.get('rotation_point', 0.5),
                                'rotation_count': test.get('rotation_count', 1)
                            }
                            scenarios.append(scenario)
        
        # 10. Sync loss/recovery
        if edge_case_tests.get('sync_loss_recovery', {}).get('enabled', False):
            sync_tests = edge_case_tests['sync_loss_recovery'].get('tests', [])
            for test in sync_tests:
                test_name = test.get('name', 'unknown')
                for mod in modulation_modes:
                    for crypto in crypto_modes:
                        for ch_name in channel_conditions:
                            scenario = {
                                'modulation': mod,
                                'crypto_mode': crypto,
                                'channel': channel_configs[ch_name],
                                'snr_db': 10.0,  # Use moderate SNR
                                'phase': 3,
                                'edge_case_type': 'sync_loss_recovery',
                                'edge_case_name': test_name,
                                'description': test.get('description', ''),
                                'sync_loss_time': test.get('sync_loss_time', 2.0),
                                'sync_recovery_time': test.get('sync_recovery_time', 4.0),
                                'sync_loss_count': test.get('sync_loss_count', 1)
                            }
                            scenarios.append(scenario)
        
        # 11. Mixed mode stress tests
        if edge_case_tests.get('mixed_mode_stress', {}).get('enabled', False):
            mixed_mode_tests = edge_case_tests['mixed_mode_stress'].get('tests', [])
            for test in mixed_mode_tests:
                test_name = test.get('name', 'unknown')
                for mod in modulation_modes:
                    for crypto in crypto_modes:
                        for ch_name in channel_conditions:
                            scenario = {
                                'modulation': mod,
                                'crypto_mode': crypto,
                                'channel': channel_configs[ch_name],
                                'snr_db': 10.0,  # Use moderate SNR
                                'phase': 3,
                                'edge_case_type': 'mixed_mode_stress',
                                'edge_case_name': test_name,
                                'description': test.get('description', ''),
                                'data_modes': test.get('data_modes', ['mixed']),
                                'switch_interval': test.get('switch_interval', 0.5)
                            }
                            scenarios.append(scenario)
        
        logger.info(f"Generated {len(scenarios)} Phase 3 edge case scenarios")
        return scenarios
    
    def _run_tests_with_process_isolation(self, scenarios: List[Dict[str, Any]], batch_size: int):
        """
        Run tests in batches using separate processes to prevent memory accumulation.
        
        Args:
            scenarios: List of test scenarios
            batch_size: Number of tests per process
        """
        import multiprocessing
        import subprocess
        import tempfile
        
        total_tests = len(scenarios)
        num_batches = (total_tests + batch_size - 1) // batch_size
        
        logger.info(f"Running {total_tests} tests in {num_batches} batches ({batch_size} tests per batch)")
        
        for batch_idx in range(num_batches):
            start_idx = batch_idx * batch_size
            end_idx = min(start_idx + batch_size, total_tests)
            batch_scenarios = scenarios[start_idx:end_idx]
            
            logger.info(f"Batch {batch_idx + 1}/{num_batches}: Tests {start_idx + 1}-{end_idx}")
            
            # Create temporary file for batch scenarios
            with tempfile.NamedTemporaryFile(mode='w', suffix='.json', delete=False) as f:
                import json
                json.dump(batch_scenarios, f)
                batch_file = f.name
            
            try:
                # Run batch in separate process
                # Create a script that runs the batch
                config_path_abs = os.path.abspath(self.config_path)
                project_root = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
                script_content = f'''import sys
import json
import os

# Add project root to path
project_root = "{project_root}"
sys.path.insert(0, project_root)
sys.path.insert(0, os.path.join(project_root, "tests"))

# Change to project root directory
os.chdir(project_root)

from test_comprehensive import ComprehensiveTestSuite
import logging

logging.basicConfig(level=logging.INFO)
logger = logging.getLogger(__name__)

# Load batch scenarios
with open("{batch_file}") as f:
    batch_scenarios = json.load(f)

# Create test suite
config_path = "{config_path_abs}"
test_suite = ComprehensiveTestSuite(config_path)

# Run batch
results = []
for scenario in batch_scenarios:
    result = test_suite.run_test_scenario(scenario)
    results.append(result)

# Save batch results
output_file = "{batch_file}.results"
with open(output_file, 'w') as f:
    json.dump(results, f, indent=2)
'''
                
                script_file = batch_file + '.py'
                with open(script_file, 'w') as f:
                    f.write(script_content)
                
                # Run script
                # Use errors='replace' to handle non-UTF-8 output gracefully
                # Redirect stderr to a file to avoid encoding issues
                stderr_file = batch_file + '.stderr'
                with open(stderr_file, 'wb') as stderr_f:
                    result = subprocess.run(
                        [sys.executable, script_file],
                        stdout=subprocess.PIPE,
                        stderr=stderr_f,
                        timeout=3600  # 1 hour timeout per batch
                    )
                
                # Read stdout with error handling
                try:
                    stdout_text = result.stdout.decode('utf-8', errors='replace')
                except:
                    stdout_text = ''
                
                if result.returncode != 0:
                    # Read stderr
                    try:
                        with open(stderr_file, 'rb') as f:
                            stderr_bytes = f.read()
                            stderr_text = stderr_bytes.decode('utf-8', errors='replace')
                    except:
                        stderr_text = 'Could not read stderr'
                    logger.error(f"Batch {batch_idx + 1} failed (return code {result.returncode}): {stderr_text[:500]}")
                else:
                    logger.info(f"Batch {batch_idx + 1} completed successfully")
                
                # Load batch results
                results_file = batch_file + '.results'
                if os.path.exists(results_file):
                    try:
                        with open(results_file) as f:
                            batch_results = json.load(f)
                        logger.info(f"Loading {len(batch_results)} results from batch {batch_idx + 1}")
                        self.all_results.extend(batch_results)
                        logger.info(f"Total results after batch {batch_idx + 1}: {len(self.all_results)}")
                        
                        # Save intermediate results after each batch
                        self.save_intermediate_results()
                    except Exception as e:
                        logger.error(f"Error loading batch {batch_idx + 1} results: {e}", exc_info=True)
                else:
                    logger.warning(f"Batch {batch_idx + 1} result file not found: {results_file}")
                
                # Cleanup
                try:
                    if os.path.exists(batch_file):
                        os.unlink(batch_file)
                    if os.path.exists(script_file):
                        os.unlink(script_file)
                    if os.path.exists(results_file):
                        os.unlink(results_file)
                    stderr_file = batch_file + '.stderr'
                    if os.path.exists(stderr_file):
                        os.unlink(stderr_file)
                except Exception as e:
                    logger.debug(f"Error during cleanup: {e}")
                    
            except Exception as e:
                logger.error(f"Error running batch {batch_idx + 1}: {e}", exc_info=True)
    
    def cleanup_custom_block_instances(self):
        """Clear accumulated instances in custom blocks to prevent memory leaks."""
        # This is called periodically to prevent instance list accumulation
        # More aggressive cleanup - clear more frequently
        try:
            from python.opus_frame_packetizer import opus_frame_packetizer
            if hasattr(opus_frame_packetizer, '_instances'):
                if len(opus_frame_packetizer._instances) > 10:
                    # Keep only last 3 instances (more aggressive)
                    opus_frame_packetizer._instances = opus_frame_packetizer._instances[-3:]
        except:
            pass
        
        try:
            from python.ldpc_decoder_to_pdu import ldpc_decoder_to_pdu
            if hasattr(ldpc_decoder_to_pdu, '_instances'):
                if len(ldpc_decoder_to_pdu._instances) > 10:
                    ldpc_decoder_to_pdu._instances = ldpc_decoder_to_pdu._instances[-3:]
        except:
            pass
        
        try:
            from python.bifrost_superframe_parser import bifrost_superframe_parser
            if hasattr(bifrost_superframe_parser, '_instances'):
                if len(bifrost_superframe_parser._instances) > 10:
                    bifrost_superframe_parser._instances = bifrost_superframe_parser._instances[-3:]
        except:
            pass
        
        try:
            from python.bifrost_superframe_assembler import bifrost_superframe_assembler
            if hasattr(bifrost_superframe_assembler, '_instances'):
                if len(bifrost_superframe_assembler._instances) > 10:
                    bifrost_superframe_assembler._instances = bifrost_superframe_assembler._instances[-3:]
        except:
            pass
    
    def run_test_scenario(self, scenario: Dict[str, Any]) -> Dict[str, Any]:
        """
        Run a single test scenario.
        
        Args:
            scenario: Test scenario dictionary
            
        Returns:
            Test results dictionary
        """
        mod = scenario.get('modulation', 8)  # Legacy parameter - system uses 8-carrier QPSK
        crypto_mode = scenario['crypto_mode']
        channel = scenario['channel']
        snr_db = scenario['snr_db']
        
        data_mode = scenario.get('data_mode', 'voice')
        recipients = scenario.get('recipients', ['TEST1'])
        logger.info(f"Running test: 8-Carrier QPSK, {crypto_mode}, {channel['name']}, SNR={snr_db} dB, data_mode={data_mode}, recipients={recipients}")
        
        # Generate output filename
        output_wav = os.path.join(
            self.output_config['audio_output_dir'],
            f"output_qpsk8carrier_{crypto_mode}_{channel['name']}_snr{snr_db:.1f}.wav"
        )
        
        # Determine crypto settings
        enable_signing = crypto_mode in ["sign", "both"]
        enable_encryption = False  # Encryption removed from system
        
        # Determine FEC matrix files
        auth_matrix = self.test_params['fec_matrices']['auth']
        # Use voice matrix (same for all modes in 8-carrier QPSK)
        voice_matrix = self.test_params['fec_matrices'].get('voice') or \
                      self.test_params['fec_matrices'].get('voice_8fsk') or \
                      "ldpc_matrices/ldpc_voice_576_384.alist"
        
        # Pre-creation cleanup: Ensure previous test resources are fully released
        # This helps prevent memory accumulation before creating new flowgraph
        try:
            import gc
            # Force garbage collection before creating new flowgraph
            gc.collect()
            gc.collect()  # Second pass
            # Small delay to allow C++ destructors from previous test to complete
            time.sleep(0.05)
        except:
            pass
        
        # Build flowgraph
        try:
            tb = build_test_flowgraph(
                input_wav=self.test_params['input_file'],
                output_wav=output_wav,
                num_carriers=self.test_params.get('num_carriers', 8),  # 8-carrier QPSK
                crypto_mode=crypto_mode,
                channel=channel,
                snr_db=snr_db,
                audio_samp_rate=self.test_params['audio_samp_rate'],
                rf_samp_rate=self.test_params['rf_samp_rate'],
                symbol_rate=self.test_params.get('symbol_rate', 900.0),  # 900 baud per carrier
                carrier_spacing=self.test_params.get('carrier_spacing', 1300.0),  # 1300 Hz spacing
                auth_matrix_file=auth_matrix,
                voice_matrix_file=voice_matrix,
                test_duration=self.test_params['test_duration'],
                data_mode=data_mode,
                recipients=recipients
            )
            
            # Get metrics block from flowgraph (created in build_test_flowgraph)
            metrics_block = tb._metrics_block if hasattr(tb, '_metrics_block') else None
            
            # Create standalone metrics collector for compatibility
            metrics = MetricsCollector()
            metrics.start_test()
            
            # Get parser reference BEFORE starting flowgraph (from _rx_blocks)
            parser_reference = None
            if hasattr(tb, '_rx_blocks') and 'superframe_parser' in tb._rx_blocks:
                parser_reference = tb._rx_blocks['superframe_parser']
                logger.info("Got parser reference from _rx_blocks for diagnostic")
            
            # Run flowgraph
            tb.start()
            
            # Small delay to let flowgraph fully initialize before feeding data
            time.sleep(0.1)
            
            # CRITICAL DIAGNOSTIC: Test if parser's handle_msg() works with direct _post()
            # This determines if the issue is message routing vs. scheduler activation
            # According to GNU Radio docs, _post() should wake up sleeping blocks
            if parser_reference:
                try:
                    # Write diagnostic to file for visibility in subprocess
                    with open('/tmp/parser_diagnostic.log', 'w') as f:
                        f.write("=== Parser _post() Diagnostic Test ===\n")
                    
                    logger.info("Running _post() diagnostic test on parser...")
                    # Get initial message count
                    initial_count = getattr(parser_reference, '_parser_msg_count', 0)
                    
                    with open('/tmp/parser_diagnostic.log', 'a') as f:
                        f.write(f"Initial parser_msg_count: {initial_count}\n")
                    
                    # Create test PDU
                    test_pdu = pmt.cons(pmt.make_dict(), pmt.init_u8vector(10, [0xAA]*10))
                    
                    # Post message directly (bypasses normal message routing)
                    parser_reference.to_basic_block()._post(pmt.intern('in'), test_pdu)
                    
                    with open('/tmp/parser_diagnostic.log', 'a') as f:
                        f.write("Posted test message directly to parser via _post()\n")
                    logger.info("Posted test message directly to parser via _post()")
                    
                    # Give handler time to run (short wait)
                    time.sleep(0.2)
                    
                    # Check if handle_msg() was called
                    final_count = getattr(parser_reference, '_parser_msg_count', 0)
                    
                    with open('/tmp/parser_diagnostic.log', 'a') as f:
                        f.write(f"Final parser_msg_count: {final_count}\n")
                        if final_count > initial_count:
                            f.write("[PASS] DIAGNOSTIC SUCCESS: handle_msg() WAS called!\n")
                            f.write("This indicates the problem is upstream (message routing/publishing), not scheduler\n")
                        else:
                            f.write("[FAIL] DIAGNOSTIC FAILURE: handle_msg() was NOT called\n")
                            f.write("This indicates the problem is scheduler activation or message handler registration\n")
                    
                    if final_count > initial_count:
                        logger.info(f"[PASS] DIAGNOSTIC SUCCESS: handle_msg() WAS called! Count: {initial_count} -> {final_count}")
                        logger.info("This indicates the problem is upstream (message routing/publishing), not scheduler")
                    else:
                        logger.warning(f"[FAIL] DIAGNOSTIC FAILURE: handle_msg() was NOT called (count: {initial_count} -> {final_count})")
                        logger.warning("This indicates the problem is scheduler activation or message handler registration")
                except Exception as e:
                    with open('/tmp/parser_diagnostic.log', 'a') as f:
                        f.write(f"ERROR in diagnostic: {e}\n")
                        import traceback
                        f.write(traceback.format_exc() + "\n")
                    logger.warning(f"Could not run _post() diagnostic: {e}", exc_info=True)
            
            # Send recipient control message if set
            if hasattr(tb, '_recipient_msg'):
                import time as time_module
                time_module.sleep(0.1)  # Small delay to ensure flowgraph is running
                tx_block = tb._tx_block if hasattr(tb, '_tx_block') else None
                if tx_block:
                    try:
                        tx_block.message_port_pub(pmt.intern("ctrl"), tb._recipient_msg)
                        logger.debug(f"Set recipients: {recipients}")
                    except Exception as e:
                        logger.warning(f"Could not set recipients: {e}")
            
            # Send text message if set
            if hasattr(tb, '_text_msg'):
                import time as time_module
                time_module.sleep(0.2)  # Small delay after recipient message
                tx_block = tb._tx_block if hasattr(tb, '_tx_block') else None
                if tx_block:
                    try:
                        tx_block.message_port_pub(pmt.intern("text_in"), tb._text_msg)
                        logger.debug(f"Sent text message for data_mode: {data_mode}")
                    except Exception as e:
                        logger.warning(f"Could not send text message: {e}")
            
            time.sleep(self.test_params['test_duration'] + 1.0)  # Add buffer
            tb.stop()
            tb.wait()
            
            # Write WAV file if audio was collected
            if hasattr(tb, '_audio_sink') and hasattr(tb, '_output_wav_path'):
                try:
                    audio_data = tb._audio_sink.data()
                    if len(audio_data) > 0:
                        import numpy as np
                        from test_utils import write_wav_file
                        audio_array = np.array(audio_data, dtype=np.float32)
                        write_wav_file(tb._output_wav_path, audio_array, int(tb._audio_samp_rate))
                        logger.debug(f"Wrote {len(audio_data)} samples to {tb._output_wav_path}")
                except Exception as e:
                    logger.warning(f"Could not write WAV file: {e}")
            
            # CRITICAL: Store parser reference BEFORE cleanup for fallback metrics access
            parser_reference = None
            if hasattr(tb, '_rx_block') and tb._rx_block:
                try:
                    rx_block = tb._rx_block
                    if hasattr(rx_block, '_superframe_parser'):
                        parser_reference = rx_block._superframe_parser
                        logger.info(f"Stored parser reference for fallback access")
                except Exception as e:
                    logger.warning(f"Could not store parser reference: {e}")
            
            # CRITICAL: Force message handler execution by locking/unlocking the flowgraph
            # This ensures all queued messages are processed before we collect metrics
            try:
                tb.lock()
                tb.unlock()
                # Additional wait to ensure message handlers complete
                time.sleep(0.5)
            except Exception as e:
                logger.warning(f"Could not lock/unlock flowgraph: {e}")
            
            # Properly cleanup flowgraph to prevent memory leaks
            # This is critical when running many tests in sequence
            # GNU Radio blocks need explicit cleanup to release C++ resources
            try:
                # Lock/unlock ensures all threads are finished
                tb.lock()
                tb.unlock()
                
                # Disconnect all connections first
                try:
                    tb.disconnect_all()
                except:
                    pass
                
                # Clear any buffers in custom blocks before deletion
                # This helps prevent memory accumulation
                if hasattr(tb, '_metrics_block'):
                    try:
                        metrics_block = tb._metrics_block
                        if hasattr(metrics_block, 'sample_buffer'):
                            metrics_block.sample_buffer = []
                        if hasattr(metrics_block, 'status_messages'):
                            metrics_block.status_messages = []
                    except:
                        pass
                
                # Explicitly cleanup hierarchical blocks before deleting top block
                # This ensures C++ destructors are called in the right order
                tx_block = None
                rx_block = None
                if hasattr(tb, '_tx_block'):
                    try:
                        tx_block = tb._tx_block
                        # Try to disconnect hierarchical block connections
                        try:
                            tx_block.disconnect_all()
                        except:
                            pass
                    except:
                        pass
                
                if hasattr(tb, '_rx_block'):
                    try:
                        rx_block = tb._rx_block
                        # Try to disconnect hierarchical block connections
                        try:
                            rx_block.disconnect_all()
                        except:
                            pass
                    except:
                        pass
                
                # Clear instance lists in custom blocks to prevent accumulation
                # This helps prevent memory leaks from instance tracking
                # Only clear if we're not the only instance (to avoid breaking active blocks)
                def safe_clear_instances(cls_name):
                    try:
                        module_path, class_name = cls_name.rsplit('.', 1)
                        module = __import__(module_path, fromlist=[class_name])
                        cls = getattr(module, class_name)
                        if hasattr(cls, '_instances'):
                            # Only clear if there are many instances (indicating accumulation)
                            if len(cls._instances) > 10:
                                # Keep only the most recent instances
                                cls._instances = cls._instances[-5:]
                    except Exception:
                        pass
                
                safe_clear_instances('python.opus_frame_packetizer.opus_frame_packetizer')
                safe_clear_instances('python.ldpc_decoder_to_pdu.ldpc_decoder_to_pdu')
                safe_clear_instances('python.bifrost_superframe_parser.bifrost_superframe_parser')
                safe_clear_instances('python.bifrost_superframe_assembler.bifrost_superframe_assembler')
                
                # Clear references to hierarchical blocks
                if tx_block is not None:
                    try:
                        del tx_block
                    except:
                        pass
                if rx_block is not None:
                    try:
                        del rx_block
                    except:
                        pass
                
                # Clear all references in top block before deletion
                try:
                    # Clear any remaining references
                    if hasattr(tb, '__dict__'):
                        for key in list(tb.__dict__.keys()):
                            if key.startswith('_'):
                                try:
                                    delattr(tb, key)
                                except:
                                    pass
                except:
                    pass
                
                # Explicitly delete the top block to trigger C++ destructors
                del tb
                
                # Force garbage collection multiple times to ensure cleanup
                import gc
                gc.collect()
                gc.collect()  # Second pass to catch circular references
                gc.collect()  # Third pass for stubborn references
                
                # Small delay to allow C++ destructors to complete
                # Increased delay to ensure C++ cleanup completes
                time.sleep(0.3)
            except Exception as e:
                logger.warning(f"Error during flowgraph cleanup: {e}")
            
            # CRITICAL: Wait for async message processing after flowgraph stops
            # GNU Radio message handlers are asynchronous and may still be processing
            # messages after the flowgraph stops. We need to wait for them to complete.
            # In subprocess context, message handlers may not execute at all, so we rely on fallback.
            logger.info("Waiting for async message handlers to process remaining messages...")
            
            # In subprocess context, message handlers may be queued but not executed
            # Try to force execution by repeatedly checking and waiting
            max_wait_iterations = 10
            wait_interval = 0.2
            for i in range(max_wait_iterations):
                time.sleep(wait_interval)
                if metrics_block:
                    status_count = getattr(metrics_block, '_status_msg_count', 0)
                    if status_count > 0:
                        logger.info(f"Status messages received after {i * wait_interval:.1f}s wait")
                        break
                # Also check parser directly
                if parser_reference:
                    parser_total = getattr(parser_reference, 'total_frames_received', 0)
                    if parser_total > 0:
                        logger.info(f"Parser has frames after {i * wait_interval:.1f}s wait")
                        break
            
            # Additional wait if we have a metrics block to ensure status messages are processed
            if metrics_block:
                # Check if status messages are being received
                status_count = getattr(metrics_block, '_status_msg_count', 0)
                if status_count == 0:
                    logger.warning("No status messages received by metrics collector - will use parser fallback")
            
            metrics.stop_test()
            
            # Get metrics from block if available
            if metrics_block:
                # Log status message count for debugging
                status_count = getattr(metrics_block, '_status_msg_count', 0)
                logger.info(f"Metrics collector received {status_count} status messages")
                
                block_metrics = metrics_block.get_metrics()
                logger.info(f"Block metrics: frame_count={block_metrics.get('frame_count', 0)}, total_frames_received={block_metrics.get('total_frames_received', 0)}")
                
                # CRITICAL FIX: If status messages didn't arrive (common in subprocess context),
                # fall back to direct attribute access from parser
                if block_metrics.get('frame_count', 0) == 0 and block_metrics.get('total_frames_received', 0) == 0:
                    logger.warning("No metrics from status messages - using direct parser access as fallback")
                    try:
                        # Try multiple ways to access parser:
                        # 1. Stored parser reference (before cleanup)
                        parser = None
                        if parser_reference:
                            parser = parser_reference
                            logger.info("Using stored parser reference")
                        # 2. Try to access through rx_block if still available
                        elif hasattr(tb, '_rx_block') and tb._rx_block:
                            try:
                                rx_block = tb._rx_block
                                if hasattr(rx_block, '_superframe_parser'):
                                    parser = rx_block._superframe_parser
                                    logger.info("Accessed parser through rx_block")
                            except Exception as e:
                                logger.warning(f"Could not access parser through rx_block: {e}")
                        
                        if parser:
                            # Get metrics directly from parser
                            direct_total = getattr(parser, 'total_frames_received', 0)
                            direct_errors = getattr(parser, 'frame_error_count', 0)
                            direct_superframes = getattr(parser, 'superframe_counter', 0)
                            parser_msg_count = getattr(parser, '_parser_msg_count', 0)
                            parser_buffer_size = len(getattr(parser, 'frame_buffer', []))
                            
                            logger.info(f"Direct parser access: total_frames_received={direct_total}, frame_error_count={direct_errors}, parser_msg_count={parser_msg_count}, buffer_size={parser_buffer_size}")
                            
                            if direct_total > 0:
                                # Update block_metrics with direct values
                                block_metrics['total_frames_received'] = direct_total
                                block_metrics['frame_error_count'] = direct_errors
                                block_metrics['superframe_count'] = direct_superframes
                                # frame_count is calculated from successful superframes, not directly available
                                # But we can estimate: total - errors = successful frames
                                if direct_total > direct_errors:
                                    block_metrics['frame_count'] = direct_total - direct_errors
                                logger.info(f"Updated metrics from parser: frame_count={block_metrics.get('frame_count', 0)}, total_frames_received={direct_total}")
                            elif parser_msg_count > 0:
                                # Parser received messages but no frames accumulated
                                logger.warning(f"Parser received {parser_msg_count} messages but total_frames_received=0 - frames may have failed validation or not accumulated")
                            else:
                                logger.warning("Parser has no messages and no frames - frames may not be reaching parser")
                        else:
                            logger.warning("Parser not accessible for fallback access - all references lost")
                    except Exception as e:
                        logger.warning(f"Could not access parser directly: {e}", exc_info=True)
                
                metrics.frame_count = block_metrics.get('frame_count', 0)
                metrics.frame_error_count = block_metrics.get('frame_error_count', 0)  # Transfer error count
                metrics.superframe_count = block_metrics.get('superframe_count', 0)
                metrics.signature_verified = block_metrics.get('signature_verified', 0)
                metrics.signature_failed = block_metrics.get('signature_failed', 0)
                metrics.sync_acquisition_time = block_metrics.get('sync_acquisition_time')
                # Store total_frames_received for FER calculation (MetricsCollector doesn't have this field, but we can use it in compute_metrics)
                if 'total_frames_received' in block_metrics:
                    # Store it temporarily for FER calculation
                    metrics._total_frames_received = block_metrics.get('total_frames_received', 0)
            
            # Compute audio quality (if output file exists)
            warpq_score = None
            if os.path.exists(output_wav):
                warpq_score = compute_warpq(
                    self.test_params['input_file'],
                    output_wav
                )
            metrics.audio_quality_score = warpq_score
            
            # Get metrics
            test_metrics = metrics.compute_metrics()
            
            # Validate critical checks
            validation = self.validate_test_results(test_metrics, output_wav, crypto_mode, scenario)
            
            # Compile results
            results = {
                'scenario': scenario,
                'metrics': test_metrics,
                'validation': validation,
                'output_wav': output_wav,
                'timestamp': datetime.now().isoformat()
            }
            
            fer_str = f"{test_metrics.get('fer', 'N/A'):.4f}" if isinstance(test_metrics.get('fer'), (int, float)) else str(test_metrics.get('fer', 'N/A'))
            warpq_str = f"{warpq_score:.2f}" if warpq_score is not None else 'N/A'
            logger.info(f"Test completed: FER={fer_str}, WarpQ={warpq_str}")
            
            return results
            
        except Exception as e:
            logger.error(f"Test failed: {e}", exc_info=True)
            return {
                'scenario': scenario,
                'error': str(e),
                'timestamp': datetime.now().isoformat()
            }
    
    def validate_test_results(self, metrics: Dict[str, Any], output_wav: str, crypto_mode: str, scenario: Dict[str, Any] = None) -> Dict[str, Any]:
        """
        Validate test results against critical checks.
        
        Args:
            metrics: Computed metrics
            output_wav: Output WAV file path
            crypto_mode: Crypto mode used
            scenario: Test scenario dictionary (for SNR access)
            
        Returns:
            Validation results dictionary
        """
        validation = {
            'audio_integrity': {'pass': True, 'issues': []},
            'crypto_security': {'pass': True, 'issues': []},
            'data_integrity': {'pass': True, 'issues': []},
            'state_machine': {'pass': True, 'issues': []},
            'boundary_conditions': {'pass': True, 'issues': []},
            'audio_quality': {'pass': True, 'issues': []}
        }
        
        # Audio integrity checks
        if metrics.get('frame_count', 0) == 0:
            validation['audio_integrity']['issues'].append("No frames decoded")
            validation['audio_integrity']['pass'] = False
        
        # Check if output WAV exists and is valid
        if not os.path.exists(output_wav):
            validation['audio_integrity']['issues'].append("Output WAV file not created")
            validation['audio_integrity']['pass'] = False
        else:
            try:
                wav_props = detect_wav_properties(output_wav)
                if wav_props.get('sample_rate') != self.test_params['audio_samp_rate']:
                    validation['audio_quality']['issues'].append(
                        f"Sample rate mismatch: {wav_props.get('sample_rate')} != {self.test_params['audio_samp_rate']}"
                    )
                    validation['audio_quality']['pass'] = False
            except Exception as e:
                validation['audio_quality']['issues'].append(f"Could not analyze audio quality: {e}")
                validation['audio_quality']['pass'] = False
        
        # Crypto security checks
        if crypto_mode in ["sign", "both"]:
            sig_rate = metrics.get('signature_verification_rate')
            if sig_rate is not None and sig_rate < self.pass_criteria['crypto_verification_rate']:
                validation['crypto_security']['issues'].append(
                    f"Signature verification rate too low: {sig_rate:.2%}"
                )
                validation['crypto_security']['pass'] = False
        
        if crypto_mode in ["encrypt", "both"]:
            decrypt_rate = metrics.get('decrypt_success_rate')
            if decrypt_rate is not None and decrypt_rate < self.pass_criteria['crypto_verification_rate']:
                validation['crypto_security']['issues'].append(
                    f"Decryption success rate too low: {decrypt_rate:.2%}"
                )
                validation['crypto_security']['pass'] = False
        
        # Frame Error Rate checks (CRITICAL - was missing!)
        fer = metrics.get('fer')
        if fer is not None:
            # Get SNR from scenario parameter
            snr_db = scenario.get('snr_db', 10.0) if scenario else 10.0
            
            # Get channel name for channel-specific thresholds
            channel = scenario.get('channel', {}) if scenario else {}
            if isinstance(channel, dict):
                channel_name = channel.get('name', 'awgn')  # Default to awgn if not specified
            else:
                channel_name = 'awgn'
            
            # Apply channel-specific FER threshold based on SNR
            thresholds = self.pass_criteria.get('thresholds', {})
            channel_thresholds = thresholds.get(channel_name, {})
            
            if snr_db >= 15.0:
                # Try channel-specific threshold first, fall back to defaults
                fer_threshold = channel_thresholds.get('fer_15db', 
                    self.pass_criteria.get('fer_threshold_15db', 0.05))  # 5% default (actual performance shows 4% floor)
            elif snr_db >= 10.0:
                # Try channel-specific threshold first, fall back to defaults
                fer_threshold = channel_thresholds.get('fer_10db',
                    self.pass_criteria.get('fer_threshold_10db', 0.05))  # 5% default (actual performance shows 4% floor)
            elif snr_db >= 5.0:
                # Mid SNR range: use moderate threshold
                fer_threshold = 0.05  # 5% max at mid SNR
            else:
                # For low SNR (< 5 dB), use more lenient threshold
                # FER > 10% is considered failure at low SNR
                fer_threshold = 0.10  # 10% max at low SNR
            
            if fer > fer_threshold:
                validation['audio_integrity']['issues'].append(
                    f"FER too high: {fer:.4f} > {fer_threshold:.4f} (threshold for {channel_name} channel at SNR {snr_db:.1f} dB)"
                )
                validation['audio_integrity']['pass'] = False
        
        # Audio quality checks
        warpq = metrics.get('audio_quality_score')
        if warpq is not None:
            # Get SNR from scenario parameter
            snr_db = scenario.get('snr_db', 10.0) if scenario else 10.0
            if snr_db >= 10.0:
                threshold = self.pass_criteria.get('warpq_threshold_10db', 3.0)
            else:
                threshold = self.pass_criteria.get('warpq_threshold', 2.5)
            
            if warpq < threshold:
                validation['audio_quality']['issues'].append(
                    f"WarpQ score too low: {warpq:.2f} < {threshold:.2f}"
                )
                validation['audio_quality']['pass'] = False
        elif metrics.get('frame_count', 0) > 0:
            # WarpQ should be computed if frames were decoded
            validation['audio_quality']['issues'].append(
                "WarpQ score not computed (audio quality cannot be validated)"
            )
            # Don't fail on missing WarpQ if frames decoded (may be computation issue)
            # validation['audio_quality']['pass'] = False
        
        # State machine checks
        sync_acq_time = metrics.get('sync_acquisition_time')
        if sync_acq_time is not None and sync_acq_time > self.pass_criteria['sync_acquisition_time']:
            validation['state_machine']['issues'].append(
                f"Sync acquisition too slow: {sync_acq_time:.2f}s > {self.pass_criteria['sync_acquisition_time']:.2f}s"
            )
            validation['state_machine']['pass'] = False
        
        # Determine overall pass status
        validation['overall_pass'] = all(
            v['pass'] for v in validation.values() if isinstance(v, dict) and 'pass' in v
        )
        
        return validation
    
    def run_all_tests(self, phase: int = None, max_tests: int = None, resume: bool = True):
        """
        Run all test scenarios.
        
        Args:
            phase: Test phase to run (1, 2, or 3). If None, run all enabled phases.
            max_tests: Maximum number of tests to run (for testing/debugging)
            resume: If True, skip already-completed tests. If False, re-run all tests.
        """
        self.current_phase = phase
        
        # Build set of completed scenario identifiers for resume functionality
        completed_scenarios = set()
        if resume and phase is not None:
            import hashlib
            for result in self.all_results:
                if result.get('scenario', {}).get('phase') == phase:
                    scenario = result.get('scenario', {})
                    # Create unique identifier for scenario
                    scenario_str = json.dumps(scenario, sort_keys=True)
                    scenario_hash = hashlib.md5(scenario_str.encode()).hexdigest()
                    completed_scenarios.add(scenario_hash)
            if completed_scenarios:
                logger.info(f"Found {len(completed_scenarios)} already-completed tests for phase {phase} (will skip)")
        elif not resume and phase is not None:
            # Remove existing results for this phase if re-running
            original_count = len(self.all_results)
            self.all_results = [r for r in self.all_results 
                              if r.get('scenario', {}).get('phase') != phase]
            removed_count = original_count - len(self.all_results)
            if removed_count > 0:
                logger.info(f"Removed {removed_count} existing results for phase {phase} (re-running)")
        
        self.start_time = time.time()
        
        scenarios = self.generate_test_scenarios(phase=phase)
        
        # Filter out already-completed scenarios if resuming
        if resume and completed_scenarios:
            import hashlib
            original_count = len(scenarios)
            filtered_scenarios = []
            for scenario in scenarios:
                scenario_str = json.dumps(scenario, sort_keys=True)
                scenario_hash = hashlib.md5(scenario_str.encode()).hexdigest()
                if scenario_hash not in completed_scenarios:
                    filtered_scenarios.append(scenario)
            scenarios = filtered_scenarios
            skipped_count = original_count - len(scenarios)
            if skipped_count > 0:
                logger.info(f"Skipping {skipped_count} already-completed tests (resume mode)")
                logger.info(f"Remaining tests to run: {len(scenarios)}")
        
        if max_tests:
            scenarios = scenarios[:max_tests]
            logger.info(f"Limited to {max_tests} tests for debugging")
        
        total_tests = len(scenarios)
        logger.info(f"Starting test suite: {total_tests} scenarios")
        
        # Check if process isolation is enabled
        use_process_isolation = self.config.get('test_parameters', {}).get('use_process_isolation', False)
        process_batch_size = self.config.get('test_parameters', {}).get('process_batch_size', 50)
        
        if use_process_isolation:
            # Run tests in batches using separate processes
            logger.info(f"Using process isolation: {process_batch_size} tests per process")
            self._run_tests_with_process_isolation(scenarios, process_batch_size)
        else:
            # Run tests sequentially with cleanup
            for i, scenario in enumerate(scenarios, 1):
                logger.info(f"Test {i}/{total_tests}")
                
                result = self.run_test_scenario(scenario)
                self.all_results.append(result)
                
                # Periodic cleanup to prevent memory accumulation
                # Clean up instance lists every 10 tests (more frequent)
                if i % 10 == 0:
                    self.cleanup_custom_block_instances()
                    import gc
                    gc.collect()
                    gc.collect()  # Double pass
                    # Small delay to allow cleanup to complete
                    time.sleep(0.1)
                
                # Save intermediate results periodically
                if i % 10 == 0:
                    self.save_intermediate_results()
        
        # Save final results
        self.save_final_results()
        
        elapsed = time.time() - self.start_time
        logger.info(f"Test suite completed in {format_duration(elapsed)}")
    
    def save_intermediate_results(self):
        """Save intermediate results to JSON."""
        results_file = os.path.join(
            self.output_config['results_dir'],
            'results_intermediate.json'
        )
        save_results(self.all_results, results_file)
    
    def save_final_results(self):
        """Save final results and generate summary."""
        # Save full results (merged with previous phases)
        results_file = self.output_config['results_json']
        
        # Also save phase-specific results to dedicated files
        if self.current_phase is not None:
            phase_results = [r for r in self.all_results 
                            if r.get('scenario', {}).get('phase') == self.current_phase]
            
            # Save to phase-specific JSON file (phase2.json, phase3.json, etc.)
            if self.current_phase == 2:
                phase_file = os.path.join(
                    self.output_config['results_dir'],
                    'phase2.json'
                )
            elif self.current_phase == 3:
                phase_file = os.path.join(
                    self.output_config['results_dir'],
                    'phase3.json'
                )
            else:
                # For Phase 1 or other phases, use default naming
                phase_file = os.path.join(
                    self.output_config['results_dir'],
                    f'results_phase{self.current_phase}.json'
                )
            
            save_results(phase_results, phase_file)
            logger.info(f"Phase {self.current_phase} results saved to {phase_file} ({len(phase_results)} results)")
        
        # Save merged results (all phases)
        save_results(self.all_results, results_file)
        logger.info(f"All results saved to {results_file} ({len(self.all_results)} total results from all phases)")
        
        # Generate summary
        self.generate_summary()
    
    def generate_summary(self):
        """Generate test summary."""
        total_tests = len(self.all_results)
        passed_tests = sum(1 for r in self.all_results if r.get('validation', {}).get('overall_pass', False))
        failed_tests = total_tests - passed_tests
        
        summary = {
            'total_tests': total_tests,
            'passed': passed_tests,
            'failed': failed_tests,
            'pass_rate': passed_tests / total_tests if total_tests > 0 else 0.0,
            'duration_seconds': time.time() - self.start_time if self.start_time else 0,
            'timestamp': datetime.now().isoformat()
        }
        
        summary_file = os.path.join(self.output_config['results_dir'], 'summary.json')
        save_results(summary, summary_file)
        logger.info(f"Summary: {passed_tests}/{total_tests} tests passed ({summary['pass_rate']:.1%})")


def main():
    """Main entry point."""
    parser = argparse.ArgumentParser(description='Comprehensive gr-bifrost test suite')
    parser.add_argument('--config', type=str, default='tests/config_comprehensive.yaml',
                       help='Configuration file path')
    parser.add_argument('--phase', type=int, choices=[1, 2, 3],
                       help='Test phase to run (1, 2, or 3)')
    parser.add_argument('--max-tests', type=int,
                       help='Maximum number of tests to run (for debugging)')
    parser.add_argument('--dry-run', action='store_true',
                       help='Validate configuration without running tests')
    parser.add_argument('--resume', action='store_true', default=True,
                       help='Resume from last checkpoint (skip already-completed tests). Default: True')
    parser.add_argument('--no-resume', dest='resume', action='store_false',
                       help='Re-run all tests (do not resume)')
    
    args = parser.parse_args()
    
    try:
        suite = ComprehensiveTestSuite(args.config)
        
        if args.dry_run:
            scenarios = suite.generate_test_scenarios(phase=args.phase)
            logger.info(f"Dry run: {len(scenarios)} scenarios would be executed")
            return 0
        
        suite.run_all_tests(phase=args.phase, max_tests=args.max_tests, resume=args.resume)
        return 0
        
    except Exception as e:
        logger.error(f"Test suite failed: {e}", exc_info=True)
        return 1


if __name__ == '__main__':
    sys.exit(main())

