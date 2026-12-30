import collections
import pathlib
import re
import subprocess
import sys

# Use the exact sampled executable and times from an unsampled run.
if len(sys.argv) not in (4, 8):
    sys.exit("FrameProfile.py EXE SAMPLES CORE_US [COPY_US PPUGPU_US SDL_US DRAIN_US]")
exe, samples, mean, *video = sys.argv[1:]
mean = float(mean)
headers = subprocess.check_output(["objdump", "-p", exe], text=True)
base = int(re.search(r"ImageBase\s+([0-9a-fA-F]+)", headers)[1], 16)
counts = collections.Counter(int(line, 16) for line in pathlib.Path(samples).read_text().splitlines())
addresses = "".join(f"{base + offset:x}\n" for offset in counts)
lines = subprocess.run(["addr2line", "-afiC", "-e", exe], input=addresses, stdout=subprocess.PIPE,
                       text=True, check=True).stdout
# Charge inline work (including shared_ptr operations) to its enclosing function.
blocks = re.split(r"(?m)^0x[0-9a-fA-F]+\n", lines)[1:]
if not counts or len(blocks) != len(counts):
    sys.exit("Missing samples or unexpected addr2line output")
groups = collections.Counter()
functions = collections.Counter()
for i, hits in enumerate(counts.values()):
    name = blocks[i].splitlines()[-2].removeprefix("R2NES::Core::")
    component = name.removeprefix("void R2NES::Core::").split("::")[0]
    if component.startswith("Mapper"):
        component = "Mapper"
    elif component in ("RAM", "VRAM"):
        component = "Memory"
    elif "Sp_counted" in name or name.startswith("__gnu_cxx::__atomic_add"):
        component = "shared_ptr / atomic"
    elif component not in ("PPU", "CPU", "Bus", "Cartridge", "APU", "NES"):
        component = "Other"
    groups[component] += hits
    functions[name] += hits

sample_count = sum(counts.values())
times = {key: mean * n / sample_count for key, n in groups.items()}
times.update(zip(("Frame copy", "PPUGPU", "SDL", "GPU drain"), map(float, video)))
total = sum(times.values())
print(f"{sample_count} samples, {total:.2f} us/frame")
for label, us in sorted(times.items(), key=lambda item: -item[1]):
    print(f"{100*us/total:6.2f}% {us:8.2f} us  {label}")

print("\nTop functions (included above)")
for label, hits in functions.most_common(15):
    us = mean * hits / sample_count
    print(f"{100*us/total:6.2f}% {us:8.2f} us  {label}")
