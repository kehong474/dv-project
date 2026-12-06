set -e
D=/mnt/d/Codes/gnc-bench/runs/deepseek-l4-001/dev
rm -rf "$D/Model"
mkdir -p "$D/Model"
for p in /mnt/d/Codes/gnc-bench/runtime/aignc/42/Model/*; do
  ln -s "$p" "$D/Model/$(basename "$p")"
done
rm -f "$D/Model/XXCubeSat_Preliminary.obj" "$D/Model/XXCubeSat_Preliminary.mtl"
cp "$D/case/XXCubeSat_Preliminary.obj" "$D/case/XXCubeSat_Preliminary.mtl" "$D/Model/"
ls "$D/Model" | wc -l
