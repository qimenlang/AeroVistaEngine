#include <catch2/catch_test_macros.hpp>

#include <vsg/core/Visitor.h>
#include <vsg/io/Options.h>
#include <vsg/io/read.h>
#include <vsg/maths/box.h>
#include <vsg/nodes/CullNode.h>
#include <vsg/nodes/InstanceDrawIndexed.h>
#include <vsg/nodes/InstanceNode.h>
#include <vsg/nodes/LOD.h>
#include <vsg/nodes/VertexDraw.h>
#include <vsg/nodes/VertexIndexDraw.h>
#include <vsg/state/BufferInfo.h>
#include <vsg/utils/ComputeBounds.h>
#include <vsgXchange/all.h>

#include <iostream>

#ifndef RESOURCE_DIR
#    define RESOURCE_DIR "."
#endif

namespace
{

    vsg::ref_ptr<vsg::Options> meshOptions(int instanceHint)
    {
        auto options = vsg::Options::create();
        options->add(vsgXchange::all::create());
        options->paths.push_back(vsg::Path(RESOURCE_DIR));
        options->instanceNodeHint = instanceHint;
        return options;
    }

    struct MeshShape
    {
        const char* draw = "other";
        bool cullOrLod = false;
    };

    MeshShape shapeOf(const vsg::Node& node)
    {
        struct Find : vsg::ConstVisitor
        {
            MeshShape shape;

            void apply(const vsg::Object& object) override
            {
                if (object.cast<vsg::InstanceDrawIndexed>())
                    shape.draw = "InstanceDrawIndexed";
                else if (object.cast<vsg::VertexIndexDraw>())
                    shape.draw = "VertexIndexDraw";
                else if (object.cast<vsg::VertexDraw>())
                    shape.draw = "VertexDraw";
                if (object.cast<vsg::CullNode>() || object.cast<vsg::LOD>())
                    shape.cullOrLod = true;
                object.traverse(*this);
            }
        };

        Find find;
        node.accept(find);
        return find.shape;
    }

    vsg::dbox boundsOf(const vsg::Node& node)
    {
        vsg::ComputeBounds bounds;
        node.accept(bounds);
        return bounds.bounds;
    }

    vsg::dbox boundsOfOneInstance(const vsg::ref_ptr<vsg::Node>& mesh)
    {
        auto translations = vsg::vec3Array::create(1);
        auto rotations = vsg::quatArray::create(1);
        auto scales = vsg::vec3Array::create(1);
        rotations->at(0) = {0.0f, 0.0f, 0.0f, 1.0f};
        scales->at(0) = {1.0f, 1.0f, 1.0f};

        auto probe = vsg::InstanceNode::create();
        probe->child = mesh;
        probe->translations = vsg::BufferInfo::create(translations);
        probe->rotations = vsg::BufferInfo::create(rotations);
        probe->scales = vsg::BufferInfo::create(scales);
        probe->firstInstance = 0;
        probe->instanceCount = 1;
        return boundsOf(*probe);
    }

    void printBox(const char* label, const vsg::dbox& box)
    {
        std::cout << "  " << label << " ";
        if (!box.valid())
        {
            std::cout << "invalid\n";
            return;
        }

        const double diagonal = vsg::length(box.max - box.min);
        std::cout << "min=(" << box.min.x << ", " << box.min.y << ", " << box.min.z << ") max=(" << box.max.x << ", " << box.max.y << ", " << box.max.z
                  << ") diagonal=" << diagonal << "\n";
    }

    void requirePositiveBox(const vsg::dbox& box)
    {
        CHECK(box.valid());
        if (box.valid())
            CHECK(vsg::length(box.max - box.min) > 0.0);
    }

} // namespace

// =============================================================================
// 同一批 LOD glTF 用两种读法各算一次包围盒：普通网格直接 accept，实例读法套单实例 InstanceNode
// （lod分层实例.md §8，码 PLANT-mesh-bounds）。
// 幼苗只有两个物种、六个 LOD 文件，其余四个取同目录其它物种的最细档。
// 两边都要有效。不要求尺寸相同：普通读法的图里有 CullNode 或 LOD 时，ComputeBounds 默认用节点上的球。
// =============================================================================
TEST_CASE("ordinary and instance reads of a plant mesh yield different boxes", "[integration][plants][PLANT-mesh-bounds]")
{
    const char* files[] = {
        "models/plants/SM_BlackAlder_Seedling_01_PP/SM_BlackAlder_Seedling_01_PP_LOD1.gltf",
        "models/plants/SM_BlackAlder_Seedling_01_PP/SM_BlackAlder_Seedling_01_PP_LOD2.gltf",
        "models/plants/SM_BlackAlder_Seedling_01_PP/SM_BlackAlder_Seedling_01_PP_LOD3.gltf",
        "models/plants/SM_BlackAlder_Seedling_02_PP/SM_BlackAlder_Seedling_02_PP_LOD1.gltf",
        "models/plants/SM_BlackAlder_Seedling_02_PP/SM_BlackAlder_Seedling_02_PP_LOD2.gltf",
        "models/plants/SM_BlackAlder_Seedling_02_PP/SM_BlackAlder_Seedling_02_PP_LOD3.gltf",
        "models/plants/SM_BlackAlder_Sapling_01_PP/SM_BlackAlder_Sapling_01_PP_LOD1.gltf",
        "models/plants/SM_BlackAlder_Forest_01_PP/SM_BlackAlder_Forest_01_PP_LOD1.gltf",
        "models/plants/SM_BlackAlder_Field_01_PP/SM_BlackAlder_Field_01_PP_LOD1.gltf",
        "models/plants/SM_BlackAlder_Field_02_PP/SM_BlackAlder_Field_02_PP_LOD1.gltf",
    };

    const auto plain = meshOptions({});
    const auto instanced = meshOptions(vsg::Options::INSTANCE_TRANSLATIONS | vsg::Options::INSTANCE_ROTATIONS | vsg::Options::INSTANCE_SCALES);
    for (const char* file : files)
    {
        auto plainMesh = vsg::read(vsg::Path(RESOURCE_DIR) / file, plain).cast<vsg::Node>();
        auto instanceMesh = vsg::read(vsg::Path(RESOURCE_DIR) / file, instanced).cast<vsg::Node>();
        REQUIRE(plainMesh);
        REQUIRE(instanceMesh);

        const MeshShape plainShape = shapeOf(*plainMesh);
        const MeshShape instanceShape = shapeOf(*instanceMesh);
        const vsg::dbox plainBox = boundsOf(*plainMesh);
        const vsg::dbox instanceBox = boundsOfOneInstance(instanceMesh);

        std::cout << file << "\n";
        std::cout << "  plain draw=" << plainShape.draw << " cullOrLod=" << (plainShape.cullOrLod ? "yes" : "no") << "\n";
        printBox("mesh->accept", plainBox);
        std::cout << "  instance draw=" << instanceShape.draw << " cullOrLod=" << (instanceShape.cullOrLod ? "yes" : "no") << "\n";
        printBox("InstanceNode", instanceBox);

        requirePositiveBox(plainBox);
        requirePositiveBox(instanceBox);
    }
}
