cd "$(dirname "$0")/../.."
P=/c/ST/STM32CubeIDE_2.3.0/STM32CubeIDE/plugins; export PATH="$(ls -d $P/com.st.stm32cube.ide.mcu.externaltools.gnu-tools-for-stm32.*/tools/bin | head -1):$(ls -d $P/com.st.stm32cube.ide.mcu.externaltools.make.win32_*/tools/bin | head -1):$PATH"
make -j8 -s bin/Release/F7Discovery.elf 2>&1 | grep -E "error|warning|undefined|Error|No rule" | grep -v "GIT\|cursorChangeCount\|RWX"; echo "build exit ${PIPESTATUS[0]}"
