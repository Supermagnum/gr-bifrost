# gr-sleipnir ITU VHF Channel Test Summary
## Rubber duck antenna, handheld operation
## Channel: ITU-R M.1225 QPSK symbols, Quality: ITU-T P.862 PESQ on Opus PCM

| Scenario | Op.SNR (FER<5%) | PESQ at max SNR | STOI at max SNR | Notes |
|----------|-----------------|-----------------|-----------------|-------|
| urban_stationary | 15 dB | 3.599 | 0.956 | df=0Hz fer=0.000 ber=0.000000 audio_snr_vs_ref_db=8.16 channel_es_n0_db=15.01 |
| urban_stationary_cfo_+100Hz | 15 dB | 3.599 | 0.956 | df=100Hz fer=0.000 ber=0.000000 audio_snr_vs_ref_db=8.16 channel_es_n0_db=14.97 |
| urban_stationary_cfo_-100Hz | 15 dB | 3.599 | 0.956 | df=-100Hz fer=0.000 ber=0.000000 audio_snr_vs_ref_db=8.16 channel_es_n0_db=15.02 |
| urban_stationary_cfo_+500Hz | 15 dB | 3.599 | 0.956 | df=500Hz fer=0.000 ber=0.000000 audio_snr_vs_ref_db=8.16 channel_es_n0_db=15.03 |
| urban_stationary_cfo_-500Hz | 15 dB | 3.495 | 0.952 | df=-500Hz fer=0.025 ber=0.002746 audio_snr_vs_ref_db=8.05 channel_es_n0_db=15.02 |
| urban_stationary_cfo_+1000Hz | 15 dB | 2.609 | 0.908 | df=1000Hz fer=0.029 ber=0.002121 audio_snr_vs_ref_db=7.10 channel_es_n0_db=15.01 |
| urban_stationary_cfo_-1000Hz | 15 dB | 3.196 | 0.937 | df=-1000Hz fer=0.025 ber=0.000170 audio_snr_vs_ref_db=7.54 channel_es_n0_db=15.01 |
| walking_city | 15 dB | 3.599 | 0.956 | df=0Hz fer=0.000 ber=0.000000 audio_snr_vs_ref_db=8.16 channel_es_n0_db=15.01 |
| walking_city_cfo_+100Hz | >15.0 dB | 2.876 | 0.919 | df=100Hz fer=0.051 ber=0.005805 audio_snr_vs_ref_db=7.69 channel_es_n0_db=15.02 |
| walking_city_cfo_-100Hz | >15.0 dB | 2.697 | 0.909 | df=-100Hz fer=0.054 ber=0.011402 audio_snr_vs_ref_db=7.39 channel_es_n0_db=15.00 |
| walking_city_cfo_+500Hz | 15 dB | 3.089 | 0.924 | df=500Hz fer=0.018 ber=0.005170 audio_snr_vs_ref_db=7.05 channel_es_n0_db=15.03 |
| walking_city_cfo_-500Hz | 15 dB | 3.510 | 0.952 | df=-500Hz fer=0.004 ber=0.000009 audio_snr_vs_ref_db=8.01 channel_es_n0_db=14.98 |
| walking_city_cfo_+1000Hz | >15.0 dB | 3.041 | 0.912 | df=1000Hz fer=0.062 ber=0.010142 audio_snr_vs_ref_db=7.58 channel_es_n0_db=14.99 |
| walking_city_cfo_-1000Hz | 15 dB | 2.878 | 0.917 | df=-1000Hz fer=0.040 ber=0.008352 audio_snr_vs_ref_db=7.31 channel_es_n0_db=14.99 |
| vehicle_50kmh | >15.0 dB | 2.296 | 0.906 | df=0Hz fer=0.135 ber=0.019195 audio_snr_vs_ref_db=6.40 channel_es_n0_db=15.00 |
| vehicle_50kmh_cfo_+100Hz | >15.0 dB | 2.006 | 0.855 | df=100Hz fer=0.153 ber=0.030701 audio_snr_vs_ref_db=4.78 channel_es_n0_db=15.01 |
| vehicle_50kmh_cfo_-100Hz | >15.0 dB | 2.272 | 0.868 | df=-100Hz fer=0.102 ber=0.012491 audio_snr_vs_ref_db=6.53 channel_es_n0_db=14.99 |
| vehicle_50kmh_cfo_+500Hz | >15.0 dB | 2.005 | 0.854 | df=500Hz fer=0.124 ber=0.017443 audio_snr_vs_ref_db=3.84 channel_es_n0_db=14.99 |
| vehicle_50kmh_cfo_-500Hz | >15.0 dB | 2.044 | 0.875 | df=-500Hz fer=0.095 ber=0.010502 audio_snr_vs_ref_db=4.67 channel_es_n0_db=15.01 |
| vehicle_50kmh_cfo_+1000Hz | >15.0 dB | 2.213 | 0.881 | df=1000Hz fer=0.105 ber=0.018400 audio_snr_vs_ref_db=4.44 channel_es_n0_db=15.00 |
| vehicle_50kmh_cfo_-1000Hz | >15.0 dB | 2.004 | 0.811 | df=-1000Hz fer=0.120 ber=0.013532 audio_snr_vs_ref_db=3.69 channel_es_n0_db=15.00 |
| vehicle_120kmh | >15.0 dB | 1.879 | 0.859 | df=0Hz fer=0.131 ber=0.024138 audio_snr_vs_ref_db=4.28 channel_es_n0_db=15.02 |
| vehicle_120kmh_cfo_+100Hz | >15.0 dB | 2.109 | 0.889 | df=100Hz fer=0.113 ber=0.021951 audio_snr_vs_ref_db=5.99 channel_es_n0_db=15.01 |
| vehicle_120kmh_cfo_-100Hz | >15.0 dB | 1.944 | 0.859 | df=-100Hz fer=0.113 ber=0.017869 audio_snr_vs_ref_db=3.71 channel_es_n0_db=15.00 |
| vehicle_120kmh_cfo_+500Hz | >15.0 dB | 2.212 | 0.894 | df=500Hz fer=0.113 ber=0.014167 audio_snr_vs_ref_db=6.77 channel_es_n0_db=15.01 |
| vehicle_120kmh_cfo_-500Hz | >15.0 dB | 1.639 | 0.781 | df=-500Hz fer=0.174 ber=0.029451 audio_snr_vs_ref_db=4.98 channel_es_n0_db=14.99 |
| vehicle_120kmh_cfo_+1000Hz | >15.0 dB | 1.907 | 0.856 | df=1000Hz fer=0.116 ber=0.024612 audio_snr_vs_ref_db=3.49 channel_es_n0_db=15.01 |
| vehicle_120kmh_cfo_-1000Hz | >15.0 dB | 1.635 | 0.793 | df=-1000Hz fer=0.160 ber=0.029536 audio_snr_vs_ref_db=3.47 channel_es_n0_db=14.99 |
| rural_open | 15 dB | 3.599 | 0.956 | df=0Hz fer=0.000 ber=0.000000 audio_snr_vs_ref_db=8.16 channel_es_n0_db=14.98 |
| rural_open_cfo_+100Hz | 15 dB | 3.237 | 0.945 | df=100Hz fer=0.007 ber=0.000028 audio_snr_vs_ref_db=7.82 channel_es_n0_db=14.99 |
| rural_open_cfo_-100Hz | 15 dB | 3.599 | 0.956 | df=-100Hz fer=0.000 ber=0.000000 audio_snr_vs_ref_db=8.16 channel_es_n0_db=15.04 |
| rural_open_cfo_+500Hz | 15 dB | 3.599 | 0.956 | df=500Hz fer=0.000 ber=0.000000 audio_snr_vs_ref_db=8.16 channel_es_n0_db=15.02 |
| rural_open_cfo_-500Hz | 15 dB | 3.599 | 0.956 | df=-500Hz fer=0.000 ber=0.000000 audio_snr_vs_ref_db=8.16 channel_es_n0_db=15.01 |
| rural_open_cfo_+1000Hz | 15 dB | 3.599 | 0.956 | df=1000Hz fer=0.000 ber=0.000000 audio_snr_vs_ref_db=8.16 channel_es_n0_db=15.01 |
| rural_open_cfo_-1000Hz | 15 dB | 3.599 | 0.956 | df=-1000Hz fer=0.000 ber=0.000000 audio_snr_vs_ref_db=8.16 channel_es_n0_db=15.01 |
| to_repeater | 15 dB | 3.599 | 0.956 | df=0Hz fer=0.000 ber=0.000000 audio_snr_vs_ref_db=8.16 channel_es_n0_db=14.99 |
| to_repeater_cfo_+100Hz | 15 dB | 3.599 | 0.956 | df=100Hz fer=0.000 ber=0.000000 audio_snr_vs_ref_db=8.16 channel_es_n0_db=15.03 |
| to_repeater_cfo_-100Hz | 15 dB | 3.599 | 0.956 | df=-100Hz fer=0.000 ber=0.000000 audio_snr_vs_ref_db=8.16 channel_es_n0_db=15.00 |
| to_repeater_cfo_+500Hz | 15 dB | 3.599 | 0.956 | df=500Hz fer=0.000 ber=0.000000 audio_snr_vs_ref_db=8.16 channel_es_n0_db=15.02 |
| to_repeater_cfo_-500Hz | 15 dB | 3.599 | 0.956 | df=-500Hz fer=0.000 ber=0.000000 audio_snr_vs_ref_db=8.16 channel_es_n0_db=15.02 |
| to_repeater_cfo_+1000Hz | 15 dB | 3.599 | 0.956 | df=1000Hz fer=0.000 ber=0.000000 audio_snr_vs_ref_db=8.16 channel_es_n0_db=15.00 |
| to_repeater_cfo_-1000Hz | 15 dB | 3.599 | 0.956 | df=-1000Hz fer=0.000 ber=0.000000 audio_snr_vs_ref_db=8.16 channel_es_n0_db=15.00 |
