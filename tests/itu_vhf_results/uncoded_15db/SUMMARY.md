# gr-sleipnir ITU VHF Channel Test Summary
## Rubber duck antenna, handheld operation
## Channel: ITU-R M.1225 QPSK symbols, Quality: ITU-T P.862 PESQ on Opus PCM

| Scenario | Op.SNR (FER<5%) | PESQ at max SNR | STOI at max SNR | Notes |
|----------|-----------------|-----------------|-----------------|-------|
| urban_stationary | 15 dB | 3.477 | 0.953 | df=0Hz fer=0.011 ber=0.000047 audio_snr_vs_ref_db=8.09 channel_es_n0_db=15.03 |
| urban_stationary_cfo_+100Hz | 15 dB | 3.006 | 0.941 | df=100Hz fer=0.029 ber=0.000076 audio_snr_vs_ref_db=6.34 channel_es_n0_db=14.96 |
| urban_stationary_cfo_-100Hz | 15 dB | 3.424 | 0.950 | df=-100Hz fer=0.007 ber=0.000028 audio_snr_vs_ref_db=7.83 channel_es_n0_db=15.04 |
| urban_stationary_cfo_+500Hz | 15 dB | 3.097 | 0.941 | df=500Hz fer=0.011 ber=0.000028 audio_snr_vs_ref_db=7.31 channel_es_n0_db=15.02 |
| urban_stationary_cfo_-500Hz | >15.0 dB | 2.667 | 0.919 | df=-500Hz fer=0.054 ber=0.001487 audio_snr_vs_ref_db=6.98 channel_es_n0_db=15.03 |
| urban_stationary_cfo_+1000Hz | 15 dB | 3.223 | 0.947 | df=1000Hz fer=0.022 ber=0.000057 audio_snr_vs_ref_db=7.88 channel_es_n0_db=15.01 |
| urban_stationary_cfo_-1000Hz | >15.0 dB | 2.396 | 0.887 | df=-1000Hz fer=0.051 ber=0.000388 audio_snr_vs_ref_db=6.08 channel_es_n0_db=15.02 |
| walking_city | 15 dB | 3.082 | 0.943 | df=0Hz fer=0.015 ber=0.000038 audio_snr_vs_ref_db=7.58 channel_es_n0_db=15.00 |
| walking_city_cfo_+100Hz | >15.0 dB | 2.257 | 0.833 | df=100Hz fer=0.116 ber=0.006828 audio_snr_vs_ref_db=6.81 channel_es_n0_db=15.02 |
| walking_city_cfo_-100Hz | >15.0 dB | 2.460 | 0.886 | df=-100Hz fer=0.080 ber=0.020710 audio_snr_vs_ref_db=6.36 channel_es_n0_db=15.01 |
| walking_city_cfo_+500Hz | >15.0 dB | 2.328 | 0.890 | df=500Hz fer=0.080 ber=0.011875 audio_snr_vs_ref_db=6.02 channel_es_n0_db=15.01 |
| walking_city_cfo_-500Hz | 15 dB | 3.393 | 0.954 | df=-500Hz fer=0.011 ber=0.000028 audio_snr_vs_ref_db=7.80 channel_es_n0_db=14.98 |
| walking_city_cfo_+1000Hz | >15.0 dB | 2.386 | 0.878 | df=1000Hz fer=0.109 ber=0.014953 audio_snr_vs_ref_db=6.71 channel_es_n0_db=15.00 |
| walking_city_cfo_-1000Hz | 15 dB | 2.788 | 0.906 | df=-1000Hz fer=0.044 ber=0.001241 audio_snr_vs_ref_db=7.31 channel_es_n0_db=14.99 |
| vehicle_50kmh | >15.0 dB | 1.880 | 0.785 | df=0Hz fer=0.193 ber=0.029063 audio_snr_vs_ref_db=4.17 channel_es_n0_db=15.00 |
| vehicle_50kmh_cfo_+100Hz | >15.0 dB | 1.631 | 0.761 | df=100Hz fer=0.204 ber=0.017169 audio_snr_vs_ref_db=4.43 channel_es_n0_db=15.01 |
| vehicle_50kmh_cfo_-100Hz | >15.0 dB | 1.962 | 0.814 | df=-100Hz fer=0.167 ber=0.020085 audio_snr_vs_ref_db=4.12 channel_es_n0_db=14.98 |
| vehicle_50kmh_cfo_+500Hz | >15.0 dB | 1.500 | 0.722 | df=500Hz fer=0.251 ber=0.049953 audio_snr_vs_ref_db=3.95 channel_es_n0_db=15.01 |
| vehicle_50kmh_cfo_-500Hz | >15.0 dB | 1.967 | 0.839 | df=-500Hz fer=0.120 ber=0.012983 audio_snr_vs_ref_db=6.04 channel_es_n0_db=15.01 |
| vehicle_50kmh_cfo_+1000Hz | >15.0 dB | 1.799 | 0.810 | df=1000Hz fer=0.160 ber=0.019915 audio_snr_vs_ref_db=5.47 channel_es_n0_db=14.99 |
| vehicle_50kmh_cfo_-1000Hz | >15.0 dB | 1.800 | 0.806 | df=-1000Hz fer=0.160 ber=0.016127 audio_snr_vs_ref_db=4.02 channel_es_n0_db=15.00 |
| vehicle_120kmh | >15.0 dB | 1.530 | 0.768 | df=0Hz fer=0.255 ber=0.031752 audio_snr_vs_ref_db=1.77 channel_es_n0_db=15.04 |
| vehicle_120kmh_cfo_+100Hz | >15.0 dB | 1.400 | 0.716 | df=100Hz fer=0.262 ber=0.044261 audio_snr_vs_ref_db=2.86 channel_es_n0_db=15.01 |
| vehicle_120kmh_cfo_-100Hz | >15.0 dB | 1.538 | 0.740 | df=-100Hz fer=0.236 ber=0.019299 audio_snr_vs_ref_db=3.50 channel_es_n0_db=15.00 |
| vehicle_120kmh_cfo_+500Hz | >15.0 dB | 1.573 | 0.748 | df=500Hz fer=0.211 ber=0.020729 audio_snr_vs_ref_db=3.84 channel_es_n0_db=15.02 |
| vehicle_120kmh_cfo_-500Hz | >15.0 dB | 1.380 | 0.658 | df=-500Hz fer=0.331 ber=0.058456 audio_snr_vs_ref_db=3.67 channel_es_n0_db=14.98 |
| vehicle_120kmh_cfo_+1000Hz | >15.0 dB | 1.566 | 0.795 | df=1000Hz fer=0.226 ber=0.028561 audio_snr_vs_ref_db=3.54 channel_es_n0_db=15.01 |
| vehicle_120kmh_cfo_-1000Hz | >15.0 dB | 1.425 | 0.683 | df=-1000Hz fer=0.280 ber=0.044725 audio_snr_vs_ref_db=3.32 channel_es_n0_db=14.98 |
| rural_open | 15 dB | 3.599 | 0.956 | df=0Hz fer=0.000 ber=0.000000 audio_snr_vs_ref_db=8.16 channel_es_n0_db=14.97 |
| rural_open_cfo_+100Hz | 15 dB | 3.599 | 0.956 | df=100Hz fer=0.000 ber=0.000000 audio_snr_vs_ref_db=8.16 channel_es_n0_db=14.97 |
| rural_open_cfo_-100Hz | 15 dB | 3.245 | 0.952 | df=-100Hz fer=0.007 ber=0.000019 audio_snr_vs_ref_db=7.75 channel_es_n0_db=15.05 |
| rural_open_cfo_+500Hz | 15 dB | 3.403 | 0.946 | df=500Hz fer=0.011 ber=0.000038 audio_snr_vs_ref_db=7.91 channel_es_n0_db=15.02 |
| rural_open_cfo_-500Hz | 15 dB | 3.254 | 0.948 | df=-500Hz fer=0.007 ber=0.000019 audio_snr_vs_ref_db=7.91 channel_es_n0_db=15.02 |
| rural_open_cfo_+1000Hz | 15 dB | 3.142 | 0.943 | df=1000Hz fer=0.015 ber=0.000038 audio_snr_vs_ref_db=7.88 channel_es_n0_db=15.03 |
| rural_open_cfo_-1000Hz | 15 dB | 2.951 | 0.941 | df=-1000Hz fer=0.015 ber=0.000038 audio_snr_vs_ref_db=7.83 channel_es_n0_db=14.99 |
| to_repeater | 15 dB | 3.502 | 0.949 | df=0Hz fer=0.007 ber=0.000019 audio_snr_vs_ref_db=7.74 channel_es_n0_db=15.00 |
| to_repeater_cfo_+100Hz | 15 dB | 3.480 | 0.950 | df=100Hz fer=0.007 ber=0.000019 audio_snr_vs_ref_db=7.62 channel_es_n0_db=15.04 |
| to_repeater_cfo_-100Hz | 15 dB | 3.121 | 0.939 | df=-100Hz fer=0.015 ber=0.000047 audio_snr_vs_ref_db=6.92 channel_es_n0_db=15.02 |
| to_repeater_cfo_+500Hz | 15 dB | 3.357 | 0.951 | df=500Hz fer=0.007 ber=0.000019 audio_snr_vs_ref_db=4.41 channel_es_n0_db=15.02 |
| to_repeater_cfo_-500Hz | 15 dB | 3.212 | 0.940 | df=-500Hz fer=0.015 ber=0.000038 audio_snr_vs_ref_db=6.64 channel_es_n0_db=15.04 |
| to_repeater_cfo_+1000Hz | 15 dB | 3.249 | 0.948 | df=1000Hz fer=0.011 ber=0.000028 audio_snr_vs_ref_db=4.33 channel_es_n0_db=15.02 |
| to_repeater_cfo_-1000Hz | 15 dB | 3.203 | 0.946 | df=-1000Hz fer=0.025 ber=0.000066 audio_snr_vs_ref_db=7.35 channel_es_n0_db=15.01 |
