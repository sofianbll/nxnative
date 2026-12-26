namespace Ryujinx.Graphics.Shader
{
    public enum ShaderStage : byte
    {
        Compute,
        Vertex,
        TessellationControl,
        TessellationEvaluation,
        Geometry,
        Fragment,

        Count,
    }

    public static class ShaderStageExtensions
    {
        extension(ShaderStage shaderStage)
        {
            /// <summary>
            /// Checks if the shader stage supports render scale.
            /// Not constant here: Pokémon Legends: Z-A renders at 1.5x and 2x, and the host writes the scales
            /// in the support buffer (nvn_mtl.m, dmsh_abi.h DMSH_SUPPORT_SCALE_OFF).
            /// </summary>
            public bool SupportsRenderScale =>
                shaderStage is ShaderStage.Vertex or ShaderStage.Fragment or ShaderStage.Compute;
            
            /// <summary>
            /// Checks if the shader stage is vertex, tessellation or geometry.
            /// </summary>
            public bool IsVtg => 
                shaderStage is ShaderStage.Vertex or
                    ShaderStage.TessellationControl or
                    ShaderStage.TessellationEvaluation or
                    ShaderStage.Geometry;
        }
        
    }
}
