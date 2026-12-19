#pragma once

#include "samplex/core/StemSplit.h"

#include <memory>
#include <string>
#include <vector>

namespace samplex::core::stems
{

/** Spleeter's U-Net (Deezer, MIT; spleeter/model/functions/unet.py) computed natively, so stem
    separation needs no external runtime and runs on every CPU and OS SampleX supports.

    Per stem: six 5x5 stride-2 convolutions (batch norm + ELU), six 5x5 stride-2 transposed
    convolutions (ELU + batch norm, skip connections to the raw convolution outputs), a 4x4
    convolution with dilation 2, sigmoid mask times the input magnitude.

    Weights come from a ".sxunet" file written by tools/stems/export_spleeter_sxunet.py from the
    official checkpoint. Results match the ONNX export of the same network (tests and
    tools/stems/README.md). Uses all CPU cores but one; never on the audio thread. */
class UNetMaskNetwork final : public MaskNetwork
{
public:
    /** Reads the weight file (about 80 MB). Null with `error` set when it is missing or broken. */
    [[nodiscard]] static std::unique_ptr<UNetMaskNetwork> load (const std::string& path, std::string& error, int threads = 0);

    ~UNetMaskNetwork() override;

    [[nodiscard]] int numStems() const override;
    [[nodiscard]] std::vector<std::string> stemNames() const;
    bool run (const std::vector<float>& input, int batch, int frames, int bins,
              std::vector<std::vector<float>>& outputs) override;
    [[nodiscard]] std::string error() const override { return lastError; }

    struct Impl;

private:
    explicit UNetMaskNetwork (std::unique_ptr<Impl>);
    std::unique_ptr<Impl> impl;
    std::string lastError;
};

} // namespace samplex::core::stems
