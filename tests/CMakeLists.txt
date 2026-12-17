add_executable(test_rf_channel test_rf_channel.cpp)
target_link_libraries(test_rf_channel PRIVATE dm32core)
add_test(NAME rf_channel COMMAND test_rf_channel)

add_executable(test_c4fm_frontend test_c4fm_frontend.cpp)
target_link_libraries(test_c4fm_frontend PRIVATE dm32core)
add_test(NAME c4fm_frontend COMMAND test_c4fm_frontend)

add_executable(test_fm_loopback test_fm_loopback.cpp)
target_link_libraries(test_fm_loopback PRIVATE dm32core)
add_test(NAME fm_loopback COMMAND test_fm_loopback)

add_executable(test_audio test_audio.cpp)
target_link_libraries(test_audio PRIVATE dm32core)
add_test(NAME audio COMMAND test_audio)

add_executable(test_modem test_modem.cpp)
target_link_libraries(test_modem PRIVATE dm32core)
add_test(NAME modem COMMAND test_modem)

add_executable(test_iq_reload test_iq_reload.cpp)
target_link_libraries(test_iq_reload PRIVATE dm32core)
add_test(NAME iq_reload COMMAND test_iq_reload)

add_executable(test_gps test_gps.cpp)
target_link_libraries(test_gps PRIVATE dm32core)
add_test(NAME gps COMMAND test_gps)

add_executable(test_fd6818 test_fd6818.cpp)
target_link_libraries(test_fd6818 PRIVATE dm32core)
add_test(NAME fd6818 COMMAND test_fd6818)

add_executable(test_codec_backup test_codec_backup.cpp)
target_link_libraries(test_codec_backup PRIVATE dm32core)
add_test(NAME codec_backup COMMAND test_codec_backup)

add_executable(test_codec_fixture test_codec_fixture.cpp)
target_link_libraries(test_codec_fixture PRIVATE dm32core)
add_test(NAME codec_fixture COMMAND test_codec_fixture)
set_tests_properties(codec_fixture PROPERTIES SKIP_RETURN_CODE 77)

add_executable(test_firmware_dual_rf test_firmware_dual_rf.cpp)
target_link_libraries(test_firmware_dual_rf PRIVATE dm32core)
add_test(NAME firmware_dual_rf COMMAND test_firmware_dual_rf)
set_tests_properties(firmware_dual_rf PROPERTIES SKIP_RETURN_CODE 77 TIMEOUT 240)

add_executable(test_prompt_fifo test_prompt_fifo.cpp)
target_link_libraries(test_prompt_fifo PRIVATE dm32core)
add_test(NAME prompt_fifo COMMAND test_prompt_fifo)
