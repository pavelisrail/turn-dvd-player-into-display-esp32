Import("env")

from pathlib import Path


def patch_esp32lib():
    project_dir = Path(env["PROJECT_DIR"])
    lib_file = project_dir / ".pio" / "libdeps" / env["PIOENV"] / "bitluni ESP32Lib" / "src" / "I2S" / "I2S_ESP32.cpp"
    if not lib_file.exists():
        print("ESP32Lib patch: library source not present yet, skipping.")
        return

    source = lib_file.read_text()
    old = "rtc_clk_apll_enable(true);\n\t\trtc_clk_apll_coeff_set(odir, sdm & 255, (sdm >> 8) & 255, sdm >> 16);"
    new = "rtc_clk_apll_enable(true, sdm & 255, (sdm >> 8) & 255, sdm >> 16, odir);"
    source = source.replace(old, new)

    old = "rtc_clk_apll_enable(true);\n\trtc_clk_apll_coeff_set(odir, sdm & 255, (sdm >> 8) & 255, sdm >> 16);"
    source = source.replace(old, new)

    lib_file.write_text(source)
    print(f"ESP32Lib patch: updated {lib_file}")


patch_esp32lib()
