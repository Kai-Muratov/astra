#pragma once

#include <filesystem>
#include <string>
#include <vector>

#include "graphics/D3D.h"
#include "graphics/Graphics.h"

namespace astra {

enum class ShaderStage { Vertex, Pixel };

class Shader {
public:
    void Compile(Graphics& graphics, const std::filesystem::path& path, const std::string& entryPoint,
        ShaderStage stage, const std::vector<D3D11_INPUT_ELEMENT_DESC>& inputLayout = {});
    void Bind(ID3D11DeviceContext* context) const;

    ShaderStage Stage() const { return m_stage; }
    ID3D11InputLayout* InputLayout() const { return m_inputLayout.Get(); }

private:
    ShaderStage m_stage = ShaderStage::Vertex;
    ComPtr<ID3D11VertexShader> m_vertexShader;
    ComPtr<ID3D11PixelShader> m_pixelShader;
    ComPtr<ID3D11InputLayout> m_inputLayout;
};

} // namespace astra
