#include "graphics/Shader.h"

#include "core/Log.h"

namespace astra {

void Shader::Compile(Graphics& graphics, const std::filesystem::path& path, const std::string& entryPoint,
    ShaderStage stage, const std::vector<D3D11_INPUT_ELEMENT_DESC>& inputLayout) {
    m_stage = stage;
    UINT flags = D3DCOMPILE_ENABLE_STRICTNESS;
#ifdef _DEBUG
    flags |= D3DCOMPILE_DEBUG | D3DCOMPILE_SKIP_OPTIMIZATION;
#else
    flags |= D3DCOMPILE_OPTIMIZATION_LEVEL3;
#endif

    ComPtr<ID3DBlob> bytecode;
    ComPtr<ID3DBlob> messages;
    const char* target = stage == ShaderStage::Vertex ? "vs_5_0" : "ps_5_0";
    const HRESULT result = D3DCompileFromFile(
        path.wstring().c_str(),
        nullptr,
        D3D_COMPILE_STANDARD_FILE_INCLUDE,
        entryPoint.c_str(),
        target,
        flags,
        0,
        bytecode.Put(),
        messages.Put());

    if (messages) {
        const std::string text(static_cast<const char*>(messages->GetBufferPointer()), messages->GetBufferSize());
        if (FAILED(result)) {
            Log::Error("Shader compilation messages for " + path.string() + ":\n" + text);
        } else if (!text.empty()) {
            Log::Warn("Shader compiler warning for " + path.string() + ":\n" + text);
        }
    }
    ThrowIfFailed(result, "D3DCompileFromFile");

    if (stage == ShaderStage::Vertex) {
        ThrowIfFailed(graphics.Device()->CreateVertexShader(
            bytecode->GetBufferPointer(), bytecode->GetBufferSize(), nullptr, m_vertexShader.Put()),
            "ID3D11Device::CreateVertexShader");
        if (!inputLayout.empty()) {
            ThrowIfFailed(graphics.Device()->CreateInputLayout(
                inputLayout.data(),
                static_cast<UINT>(inputLayout.size()),
                bytecode->GetBufferPointer(),
                bytecode->GetBufferSize(),
                m_inputLayout.Put()),
                "ID3D11Device::CreateInputLayout");
        }
    } else {
        ThrowIfFailed(graphics.Device()->CreatePixelShader(
            bytecode->GetBufferPointer(), bytecode->GetBufferSize(), nullptr, m_pixelShader.Put()),
            "ID3D11Device::CreatePixelShader");
    }
}

void Shader::Bind(ID3D11DeviceContext* context) const {
    if (m_stage == ShaderStage::Vertex) {
        context->VSSetShader(m_vertexShader.Get(), nullptr, 0);
    } else {
        context->PSSetShader(m_pixelShader.Get(), nullptr, 0);
    }
}

} // namespace astra
