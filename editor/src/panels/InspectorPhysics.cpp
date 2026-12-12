#include "Editor.h"

#include "EditorUtil.h"

#include "tools/NativeFileDialog.h"

#include "hyko/AssetPath.h"
#include "hyko/Mesh.h"
#include "hyko/Shader.h"
#include "hyko/SpriteAsset.h"
#include "hyko/TilemapOps.h"

#include <imgui.h>
#include <imgui_internal.h>

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <string>

#include "panels/InspectorWidgets.h"

using namespace hyko::editor_detail;

void Editor::DrawInspectorPhysics(hyko::Entity* entity) {
        if (entity->collider) {
            ImGui::PushID("BoxCollider");
            const SectionMenu menu = DrawSectionHeader("Box Collider", true);
            if (menu.remove) {
                m_Scene.RemoveComponent(entity->id, hyko::ComponentType::BoxCollider);
            } else if (menu.open) {
                if (menu.reset) {
                    *entity->collider = hyko::BoxColliderComponent{};
                }
                hyko::BoxColliderComponent& collider = *entity->collider;
                ImGui::TextUnformatted("Offset");
                DragAxes("offset", &collider.offset.x, 0.02f, 0.0f, 0.0f);
                ImGui::TextUnformatted("Half size");
                DragAxes("extents", &collider.halfExtents.x, 0.02f, 0.0f, 100.0f);
                collider.halfExtents.x = std::max(collider.halfExtents.x, 0.0f);
                collider.halfExtents.y = std::max(collider.halfExtents.y, 0.0f);
                DragInputFloat("friction", "Friction", &collider.friction, 0.01f, 0.0f, 5.0f, "%.2f");
                DragInputFloat("restitution", "Bounce", &collider.restitution, 0.01f, 0.0f, 1.0f, "%.2f");
                DragInputFloat("density", "Density", &collider.density, 0.01f, 0.0f, 50.0f, "%.2f");
                ImGui::Checkbox("Sensor", &collider.sensor);
                ImGui::Checkbox("One way", &collider.oneWay);
                int cat = static_cast<int>(collider.categoryBits & 0xFFFFu);
                if (ImGui::InputInt("Category bits", &cat)) {
                    collider.categoryBits = static_cast<std::uint64_t>(std::max(cat, 0));
                }
                int mask = static_cast<int>(collider.maskBits & 0xFFFFu);
                if (ImGui::InputInt("Mask bits", &mask)) {
                    collider.maskBits = mask < 0 ? hyko::PhysicsLayer2D::All : static_cast<std::uint64_t>(mask);
                }
            }
            ImGui::PopID();
        }

        if (entity->circleCollider) {
            ImGui::PushID("CircleCollider2D");
            const SectionMenu menu = DrawSectionHeader("Circle Collider 2D", true);
            if (menu.remove) {
                m_Scene.RemoveComponent(entity->id, hyko::ComponentType::CircleCollider2D);
            } else if (menu.open) {
                if (menu.reset) {
                    *entity->circleCollider = hyko::CircleCollider2DComponent{};
                }
                hyko::CircleCollider2DComponent& c = *entity->circleCollider;
                ImGui::TextUnformatted("Offset");
                DragAxes("offset", &c.offset.x, 0.02f, 0.0f, 0.0f);
                DragInputFloat("radius", "Radius", &c.radius, 0.01f, 0.01f, 100.0f, "%.2f");
                DragInputFloat("friction", "Friction", &c.friction, 0.01f, 0.0f, 5.0f, "%.2f");
                DragInputFloat("restitution", "Bounce", &c.restitution, 0.01f, 0.0f, 1.0f, "%.2f");
                DragInputFloat("density", "Density", &c.density, 0.01f, 0.0f, 50.0f, "%.2f");
                ImGui::Checkbox("Sensor", &c.sensor);
            }
            ImGui::PopID();
        }

        if (entity->capsuleCollider) {
            ImGui::PushID("CapsuleCollider2D");
            const SectionMenu menu = DrawSectionHeader("Capsule Collider 2D", true);
            if (menu.remove) {
                m_Scene.RemoveComponent(entity->id, hyko::ComponentType::CapsuleCollider2D);
            } else if (menu.open) {
                if (menu.reset) {
                    *entity->capsuleCollider = hyko::CapsuleCollider2DComponent{};
                }
                hyko::CapsuleCollider2DComponent& c = *entity->capsuleCollider;
                ImGui::TextUnformatted("Offset");
                DragAxes("offset", &c.offset.x, 0.02f, 0.0f, 0.0f);
                DragInputFloat("radius", "Radius", &c.radius, 0.01f, 0.01f, 100.0f, "%.2f");
                DragInputFloat("height", "Height", &c.height, 0.01f, 0.02f, 100.0f, "%.2f");
                DragInputFloat("friction", "Friction", &c.friction, 0.01f, 0.0f, 5.0f, "%.2f");
                DragInputFloat("restitution", "Bounce", &c.restitution, 0.01f, 0.0f, 1.0f, "%.2f");
                DragInputFloat("density", "Density", &c.density, 0.01f, 0.0f, 50.0f, "%.2f");
                ImGui::Checkbox("Sensor", &c.sensor);
            }
            ImGui::PopID();
        }

        if (entity->polygonCollider) {
            ImGui::PushID("PolygonCollider2D");
            const SectionMenu menu = DrawSectionHeader("Polygon Collider 2D", true);
            if (menu.remove) {
                m_Scene.RemoveComponent(entity->id, hyko::ComponentType::PolygonCollider2D);
            } else if (menu.open) {
                if (menu.reset) {
                    *entity->polygonCollider = hyko::PolygonCollider2DComponent{};
                }
                hyko::PolygonCollider2DComponent& p = *entity->polygonCollider;
                ImGui::TextUnformatted("Offset");
                DragAxes("offset", &p.offset.x, 0.02f, 0.0f, 0.0f);
                DragInputFloat("friction", "Friction", &p.friction, 0.01f, 0.0f, 5.0f, "%.2f");
                DragInputFloat("restitution", "Bounce", &p.restitution, 0.01f, 0.0f, 1.0f, "%.2f");
                DragInputFloat("density", "Density", &p.density, 0.01f, 0.0f, 50.0f, "%.2f");
                ImGui::Checkbox("Sensor", &p.sensor);
                ImGui::Text("Vertices: %zu", p.points.size());
                for (std::size_t i = 0; i < p.points.size(); ++i) {
                    ImGui::PushID(static_cast<int>(i));
                    DragAxes("pt", &p.points[i].x, 0.02f, 0.0f, 0.0f);
                    ImGui::PopID();
                }
                if (p.points.size() < 8 && ImGui::SmallButton("Add Vertex")) {
                    p.points.push_back(glm::vec2(0.0f, 0.0f));
                }
                if (p.points.size() > 3) {
                    ImGui::SameLine();
                    if (ImGui::SmallButton("Remove Last")) {
                        p.points.pop_back();
                    }
                }
            }
            ImGui::PopID();
        }

        if (entity->joint2D) {
            ImGui::PushID("Joint2D");
            const SectionMenu menu = DrawSectionHeader("Joint 2D", true);
            if (menu.remove) {
                m_Scene.RemoveComponent(entity->id, hyko::ComponentType::Joint2D);
            } else if (menu.open) {
                if (menu.reset) {
                    *entity->joint2D = hyko::Joint2DComponent{};
                }
                hyko::Joint2DComponent& j = *entity->joint2D;
                const char* jointTypes[] = {"Distance", "Revolute", "Weld", "Prismatic"};
                int jt = static_cast<int>(j.type);
                ImGui::SetNextItemWidth(-FLT_MIN);
                if (ImGui::Combo("##joint-type", &jt, jointTypes, 4)) {
                    j.type = static_cast<hyko::Joint2DType>(jt);
                }
                int connected = static_cast<int>(j.connectedEntity);
                if (ImGui::InputInt("Connected ID", &connected)) {
                    j.connectedEntity = connected > 0 ? static_cast<hyko::EntityId>(connected) : hyko::kNullEntity;
                }
                ImGui::TextUnformatted("Local Anchor A");
                DragAxes("anchorA", &j.localAnchorA.x, 0.02f, 0.0f, 0.0f);
                ImGui::TextUnformatted("Local Anchor B");
                DragAxes("anchorB", &j.localAnchorB.x, 0.02f, 0.0f, 0.0f);
                ImGui::Checkbox("Collide connected", &j.collideConnected);
                if (j.type == hyko::Joint2DType::Distance) {
                    DragInputFloat("length", "Length", &j.length, 0.02f, 0.01f, 100.0f, "%.2f");
                    ImGui::Checkbox("Enable spring", &j.enableSpring);
                    if (j.enableSpring) {
                        DragInputFloat("hertz", "Hertz", &j.hertz, 0.05f, 0.0f, 30.0f, "%.2f");
                        DragInputFloat("damping", "Damping", &j.dampingRatio, 0.02f, 0.0f, 2.0f, "%.2f");
                    }
                } else if (j.type == hyko::Joint2DType::Revolute) {
                    ImGui::Checkbox("Enable limit", &j.enableLimit);
                    if (j.enableLimit) {
                        DragInputFloat("lowerAngle", "Lower angle", &j.lowerAngle, 0.02f, -3.14f, 3.14f, "%.2f");
                        DragInputFloat("upperAngle", "Upper angle", &j.upperAngle, 0.02f, -3.14f, 3.14f, "%.2f");
                    }
                    ImGui::Checkbox("Enable motor", &j.enableMotor);
                    if (j.enableMotor) {
                        DragInputFloat("motorSpeed", "Motor speed", &j.motorSpeed, 0.05f, -50.0f, 50.0f, "%.2f");
                        DragInputFloat("maxTorque", "Max torque", &j.maxMotorTorque, 0.1f, 0.0f, 1000.0f, "%.2f");
                    }
                } else if (j.type == hyko::Joint2DType::Weld) {
                    DragInputFloat("linearHertz", "Linear hertz", &j.linearHertz, 0.05f, 0.0f, 30.0f, "%.2f");
                    DragInputFloat("angularHertz", "Angular hertz", &j.angularHertz, 0.05f, 0.0f, 30.0f, "%.2f");
                } else if (j.type == hyko::Joint2DType::Prismatic) {
                    ImGui::TextUnformatted("Local Axis A");
                    DragAxes("axisA", &j.localAxisA.x, 0.02f, 0.0f, 0.0f);
                    ImGui::Checkbox("Enable limit", &j.enableLimit);
                    if (j.enableLimit) {
                        DragInputFloat("lowerTrans", "Lower limit", &j.lowerTranslation, 0.02f, -100.0f, 100.0f, "%.2f");
                        DragInputFloat("upperTrans", "Upper limit", &j.upperTranslation, 0.02f, -100.0f, 100.0f, "%.2f");
                    }
                    ImGui::Checkbox("Enable motor", &j.enableMotor);
                    if (j.enableMotor) {
                        DragInputFloat("motorSpeed", "Motor speed", &j.motorSpeed, 0.05f, -50.0f, 50.0f, "%.2f");
                        DragInputFloat("maxForce", "Max force", &j.maxMotorForce, 0.1f, 0.0f, 1000.0f, "%.2f");
                    }
                }
            }
            ImGui::PopID();
        }

        if (entity->rigidbody) {
            ImGui::PushID("Rigidbody");
            const SectionMenu menu = DrawSectionHeader("Rigidbody", true);
            if (menu.remove) {
                m_Scene.RemoveComponent(entity->id, hyko::ComponentType::Rigidbody);
            } else if (menu.open) {
                if (menu.reset) {
                    *entity->rigidbody = hyko::RigidbodyComponent{};
                }
                hyko::RigidbodyComponent& body = *entity->rigidbody;
                const char* types[] = {"Static", "Kinematic", "Dynamic"};
                int type = static_cast<int>(body.type);
                ImGui::SetNextItemWidth(-FLT_MIN);
                if (ImGui::Combo("##body-type", &type, types, 3)) {
                    body.type = static_cast<hyko::BodyType>(type);
                }
                DragInputFloat("gravity", "Gravity", &body.gravityScale, 0.01f, -10.0f, 10.0f, "%.2f");
                DragInputFloat("damping", "Damping", &body.linearDamping, 0.01f, 0.0f, 20.0f, "%.2f");
                ImGui::Checkbox("Fixed rotation", &body.fixedRotation);
            }
            ImGui::PopID();
        }

        if (entity->boxCollider3D) {
            ImGui::PushID("BoxCollider3D");
            const SectionMenu menu = DrawSectionHeader("Box Collider 3D", true);
            if (menu.remove) {
                m_Scene.RemoveComponent(entity->id, hyko::ComponentType::BoxCollider3D);
            } else if (menu.open) {
                if (menu.reset) {
                    *entity->boxCollider3D = hyko::BoxCollider3DComponent{};
                }
                hyko::BoxCollider3DComponent& collider = *entity->boxCollider3D;
                ImGui::TextUnformatted("Offset");
                DragAxes3("offset", &collider.offset.x, 0.02f, 0.0f, 0.0f);
                ImGui::TextUnformatted("Half size");
                DragAxes3("extents", &collider.halfExtents.x, 0.02f, 0.0f, 100.0f);
                collider.halfExtents = glm::max(collider.halfExtents, glm::vec3(0.0f));
                EditColliderSurface(
                    collider.friction,
                    collider.restitution,
                    &collider.density,
                    collider.sensor,
                    collider.categoryBits,
                    collider.maskBits);
            }
            ImGui::PopID();
        }

        if (entity->sphereCollider3D) {
            ImGui::PushID("SphereCollider3D");
            const SectionMenu menu = DrawSectionHeader("Sphere Collider 3D", true);
            if (menu.remove) {
                m_Scene.RemoveComponent(entity->id, hyko::ComponentType::SphereCollider3D);
            } else if (menu.open) {
                if (menu.reset) {
                    *entity->sphereCollider3D = hyko::SphereCollider3DComponent{};
                }
                hyko::SphereCollider3DComponent& collider = *entity->sphereCollider3D;
                ImGui::TextUnformatted("Offset");
                DragAxes3("offset", &collider.offset.x, 0.02f, 0.0f, 0.0f);
                DragInputFloat("radius", "Radius", &collider.radius, 0.01f, 0.01f, 100.0f, "%.2f");
                EditColliderSurface(
                    collider.friction,
                    collider.restitution,
                    &collider.density,
                    collider.sensor,
                    collider.categoryBits,
                    collider.maskBits);
            }
            ImGui::PopID();
        }

        if (entity->capsuleCollider3D) {
            ImGui::PushID("CapsuleCollider3D");
            const SectionMenu menu = DrawSectionHeader("Capsule Collider 3D", true);
            if (menu.remove) {
                m_Scene.RemoveComponent(entity->id, hyko::ComponentType::CapsuleCollider3D);
            } else if (menu.open) {
                if (menu.reset) {
                    *entity->capsuleCollider3D = hyko::CapsuleCollider3DComponent{};
                }
                hyko::CapsuleCollider3DComponent& collider = *entity->capsuleCollider3D;
                ImGui::TextUnformatted("Offset");
                DragAxes3("offset", &collider.offset.x, 0.02f, 0.0f, 0.0f);
                DragInputFloat("radius", "Radius", &collider.radius, 0.01f, 0.01f, 100.0f, "%.2f");
                DragInputFloat("height", "Height", &collider.height, 0.01f, 0.02f, 100.0f, "%.2f");
                EditColliderSurface(
                    collider.friction,
                    collider.restitution,
                    &collider.density,
                    collider.sensor,
                    collider.categoryBits,
                    collider.maskBits);
            }
            ImGui::PopID();
        }

        if (entity->convexHullCollider3D) {
            ImGui::PushID("ConvexHullCollider3D");
            const SectionMenu menu = DrawSectionHeader("Convex Hull Collider 3D", true);
            if (menu.remove) {
                m_Scene.RemoveComponent(entity->id, hyko::ComponentType::ConvexHullCollider3D);
            } else if (menu.open) {
                if (menu.reset) {
                    *entity->convexHullCollider3D = hyko::ConvexHullCollider3DComponent{};
                }
                hyko::ConvexHullCollider3DComponent& collider = *entity->convexHullCollider3D;
                ImGui::TextUnformatted("Offset");
                DragAxes3("offset", &collider.offset.x, 0.02f, 0.0f, 0.0f);
                ImGui::Checkbox("From mesh", &collider.fromMesh);
                if (!collider.fromMesh) {
                    ImGui::Text("Points: %zu", collider.points.size());
                    for (std::size_t i = 0; i < collider.points.size(); ++i) {
                        ImGui::PushID(static_cast<int>(i));
                        DragAxes3("pt", &collider.points[i].x, 0.02f, 0.0f, 0.0f);
                        ImGui::PopID();
                    }
                    if (ImGui::SmallButton("Add Point")) {
                        collider.points.push_back(glm::vec3(0.0f));
                    }
                    if (collider.points.size() > 4) {
                        ImGui::SameLine();
                        if (ImGui::SmallButton("Remove Last")) {
                            collider.points.pop_back();
                        }
                    }
                }
                EditColliderSurface(
                    collider.friction,
                    collider.restitution,
                    &collider.density,
                    collider.sensor,
                    collider.categoryBits,
                    collider.maskBits);
            }
            ImGui::PopID();
        }

        if (entity->meshCollider3D) {
            ImGui::PushID("MeshCollider3D");
            const SectionMenu menu = DrawSectionHeader("Mesh Collider 3D", true);
            if (menu.remove) {
                m_Scene.RemoveComponent(entity->id, hyko::ComponentType::MeshCollider3D);
            } else if (menu.open) {
                if (menu.reset) {
                    *entity->meshCollider3D = hyko::MeshCollider3DComponent{};
                }
                hyko::MeshCollider3DComponent& collider = *entity->meshCollider3D;
                ImGui::TextUnformatted("Offset");
                DragAxes3("offset", &collider.offset.x, 0.02f, 0.0f, 0.0f);
                const char* kinds[] = {"Cube", "Sphere", "Plane", "Capsule", "Cylinder", "Torus"};
                const int kindIndex = static_cast<int>(collider.primitive);
                const std::string meshLabel = collider.meshPath.empty()
                    ? std::string(kinds[std::clamp(kindIndex, 0, 5)])
                    : std::filesystem::path(collider.meshPath).filename().string();
                const float thumb = 36.0f;
                const ImVec2 cursor = ImGui::GetCursorScreenPos();
                ImGui::Dummy(ImVec2(thumb, thumb));
                if (collider.meshPath.empty()) {
                    MeshPicker::DrawPrimitivePreview(
                        ImGui::GetWindowDrawList(),
                        collider.primitive,
                        cursor,
                        ImVec2(cursor.x + thumb, cursor.y + thumb));
                } else {
                    ImDrawList* draw = ImGui::GetWindowDrawList();
                    draw->AddRectFilled(cursor, ImVec2(cursor.x + thumb, cursor.y + thumb), ImGui::GetColorU32(ImVec4(0.16f, 0.17f, 0.20f, 1.0f)), 3.0f);
                    draw->AddRect(cursor, ImVec2(cursor.x + thumb, cursor.y + thumb), IM_COL32(90, 200, 210, 220), 3.0f);
                    const ImVec2 ts = ImGui::CalcTextSize("3D");
                    draw->AddText(ImVec2(cursor.x + (thumb - ts.x) * 0.5f, cursor.y + (thumb - ts.y) * 0.5f), IM_COL32(90, 200, 210, 255), "3D");
                }
                if (ImGui::BeginDragDropTarget()) {
                    if (const ImGuiPayload* payload = ImGui::AcceptDragDropPayload(kAssetPayload)) {
                        const char* text = static_cast<const char*>(payload->Data);
                        if (text != nullptr) {
                            const std::filesystem::path path(text);
                            if (IsModelPath(path)) {
                                collider.meshPath = MakeAssetId(path);
                            }
                        }
                    }
                    ImGui::EndDragDropTarget();
                }
                ImGui::SameLine();
                ImGui::BeginGroup();
                ImGui::TextUnformatted(meshLabel.c_str());
                if (collider.meshPath.empty()) {
                    ImGui::TextDisabled("Default primitive");
                } else {
                    ImGui::TextDisabled("%s", collider.meshPath.c_str());
                }
                ImGui::EndGroup();
                if (ImGui::Button("Select Mesh...")) {
                    OpenMeshPickerForCollider(entity->id);
                }
                if (!collider.meshPath.empty()) {
                    ImGui::SameLine();
                    if (ImGui::Button("Clear Model")) {
                        collider.meshPath.clear();
                    }
                }
                EditColliderSurface(
                    collider.friction,
                    collider.restitution,
                    nullptr,
                    collider.sensor,
                    collider.categoryBits,
                    collider.maskBits);
                SectionNote("Mesh colliders are static. A dynamic rigidbody on this entity is simulated as static.");
            }
            ImGui::PopID();
        }

        if (entity->rigidbody3D) {
            ImGui::PushID("Rigidbody3D");
            const SectionMenu menu = DrawSectionHeader("Rigidbody 3D", true);
            if (menu.remove) {
                m_Scene.RemoveComponent(entity->id, hyko::ComponentType::Rigidbody3D);
            } else if (menu.open) {
                if (menu.reset) {
                    *entity->rigidbody3D = hyko::Rigidbody3DComponent{};
                }
                hyko::Rigidbody3DComponent& body = *entity->rigidbody3D;
                const char* types[] = {"Static", "Kinematic", "Dynamic"};
                int type = static_cast<int>(body.type);
                ImGui::SetNextItemWidth(-FLT_MIN);
                if (ImGui::Combo("##body3d-type", &type, types, 3)) {
                    body.type = static_cast<hyko::BodyType>(type);
                }
                DragInputFloat("gravity", "Gravity", &body.gravityScale, 0.01f, -10.0f, 10.0f, "%.2f");
                DragInputFloat("damping", "Damping", &body.linearDamping, 0.01f, 0.0f, 20.0f, "%.2f");
                DragInputFloat("angular", "Angular damping", &body.angularDamping, 0.01f, 0.0f, 20.0f, "%.2f");
                ImGui::Checkbox("Lock X", &body.lockTranslationX);
                ImGui::SameLine();
                ImGui::Checkbox("Lock Y", &body.lockTranslationY);
                ImGui::SameLine();
                ImGui::Checkbox("Lock Z", &body.lockTranslationZ);
                ImGui::Checkbox("Lock rot X", &body.lockRotationX);
                ImGui::SameLine();
                ImGui::Checkbox("Lock rot Y", &body.lockRotationY);
                ImGui::SameLine();
                ImGui::Checkbox("Lock rot Z", &body.lockRotationZ);
            }
            ImGui::PopID();
        }

        if (entity->joint3D) {
            ImGui::PushID("Joint3D");
            const SectionMenu menu = DrawSectionHeader("Joint 3D", true);
            if (menu.remove) {
                m_Scene.RemoveComponent(entity->id, hyko::ComponentType::Joint3D);
            } else if (menu.open) {
                if (menu.reset) {
                    *entity->joint3D = hyko::Joint3DComponent{};
                }
                hyko::Joint3DComponent& joint = *entity->joint3D;
                const char* jointTypes[] = {"Hinge", "Fixed", "Point", "Slider"};
                int kind = static_cast<int>(joint.type);
                ImGui::SetNextItemWidth(-FLT_MIN);
                if (ImGui::Combo("##joint3d-type", &kind, jointTypes, 4)) {
                    joint.type = static_cast<hyko::Joint3DType>(kind);
                }
                int connected = static_cast<int>(joint.connectedEntity);
                if (ImGui::InputInt("Connected ID", &connected)) {
                    joint.connectedEntity = connected > 0 ? static_cast<hyko::EntityId>(connected) : hyko::kNullEntity;
                }
                ImGui::TextUnformatted("Local anchor A");
                DragAxes3("anchorA", &joint.localAnchorA.x, 0.02f, 0.0f, 0.0f);
                ImGui::TextUnformatted("Local anchor B");
                DragAxes3("anchorB", &joint.localAnchorB.x, 0.02f, 0.0f, 0.0f);
                ImGui::TextUnformatted("Local axis");
                DragAxes3("axis", &joint.localAxis.x, 0.02f, 0.0f, 0.0f);
                ImGui::Checkbox("Collide connected", &joint.collideConnected);
                if (joint.type == hyko::Joint3DType::Hinge || joint.type == hyko::Joint3DType::Slider) {
                    ImGui::Checkbox("Enable limit", &joint.enableLimit);
                    if (joint.enableLimit) {
                        DragInputFloat("lower", "Lower limit", &joint.lowerLimit, 0.02f, -10.0f, 10.0f, "%.2f");
                        DragInputFloat("upper", "Upper limit", &joint.upperLimit, 0.02f, -10.0f, 10.0f, "%.2f");
                    }
                    ImGui::Checkbox("Enable motor", &joint.enableMotor);
                    if (joint.enableMotor) {
                        DragInputFloat("motorSpeed", "Motor speed", &joint.motorSpeed, 0.05f, -50.0f, 50.0f, "%.2f");
                        DragInputFloat("maxTorque", "Max torque", &joint.maxMotorTorque, 0.1f, 0.0f, 1000.0f, "%.2f");
                    }
                }
            }
            ImGui::PopID();
        }

        if (entity->character3D) {
            ImGui::PushID("CharacterController3D");
            const SectionMenu menu = DrawSectionHeader("Character Controller 3D", true);
            if (menu.remove) {
                m_Scene.RemoveComponent(entity->id, hyko::ComponentType::CharacterController3D);
            } else if (menu.open) {
                if (menu.reset) {
                    *entity->character3D = hyko::CharacterController3DComponent{};
                }
                hyko::CharacterController3DComponent& character = *entity->character3D;
                DragInputFloat("radius", "Radius", &character.radius, 0.01f, 0.05f, 5.0f, "%.2f");
                DragInputFloat("height", "Height", &character.height, 0.01f, 0.1f, 10.0f, "%.2f");
                DragInputFloat("slope", "Max slope", &character.maxSlopeDegrees, 0.2f, 0.0f, 89.0f, "%.1f");
                DragInputFloat("step", "Step height", &character.stepHeight, 0.01f, 0.0f, 2.0f, "%.2f");
                DragInputFloat("mass", "Mass", &character.mass, 0.5f, 0.1f, 500.0f, "%.1f");
                EditLayerBits("Category bits", character.categoryBits);
                EditLayerBits("Mask bits", character.maskBits);
            }
            ImGui::PopID();
        }

        if (entity->navAgent2D) {
            ImGui::PushID("NavAgent2D");
            const SectionMenu menu = DrawSectionHeader("Nav Agent 2D", true);
            if (menu.remove) {
                m_Scene.RemoveComponent(entity->id, hyko::ComponentType::NavAgent2D);
            } else if (menu.open) {
                if (menu.reset) {
                    *entity->navAgent2D = hyko::NavAgent2DComponent{};
                }
                hyko::NavAgent2DComponent& agent = *entity->navAgent2D;
                DragInputFloat("speed", "Speed", &agent.speed, 0.05f, 0.0f, 50.0f, "%.2f");
                DragInputFloat("stop", "Stopping distance", &agent.stoppingDistance, 0.01f, 0.0f, 5.0f, "%.2f");
                ImGui::Checkbox("Allow diagonal", &agent.allowDiagonal);
                ImGui::Checkbox("Auto repath", &agent.autoRepath);
            }
            ImGui::PopID();
        }

        if (entity->navAgent3D) {
            ImGui::PushID("NavAgent3D");
            const SectionMenu menu = DrawSectionHeader("Nav Agent 3D", true);
            if (menu.remove) {
                m_Scene.RemoveComponent(entity->id, hyko::ComponentType::NavAgent3D);
            } else if (menu.open) {
                if (menu.reset) {
                    *entity->navAgent3D = hyko::NavAgent3DComponent{};
                }
                hyko::NavAgent3DComponent& agent = *entity->navAgent3D;
                DragInputFloat("speed", "Speed", &agent.speed, 0.05f, 0.0f, 50.0f, "%.2f");
                DragInputFloat("accel", "Acceleration", &agent.acceleration, 0.05f, 0.1f, 100.0f, "%.2f");
                DragInputFloat("radius", "Radius", &agent.radius, 0.01f, 0.05f, 5.0f, "%.2f");
                DragInputFloat("height", "Height", &agent.height, 0.01f, 0.1f, 10.0f, "%.2f");
                DragInputFloat("stop", "Stopping distance", &agent.stoppingDistance, 0.01f, 0.0f, 5.0f, "%.2f");
                ImGui::Checkbox("Crowd avoidance", &agent.crowdAvoidance);
            }
            ImGui::PopID();
        }

        if (entity->offMeshLink3D) {
            ImGui::PushID("OffMeshLink3D");
            const SectionMenu menu = DrawSectionHeader("Off Mesh Link 3D", true);
            if (menu.remove) {
                m_Scene.RemoveComponent(entity->id, hyko::ComponentType::OffMeshLink3D);
            } else if (menu.open) {
                if (menu.reset) {
                    *entity->offMeshLink3D = hyko::OffMeshLink3DComponent{};
                }
                hyko::OffMeshLink3DComponent& link = *entity->offMeshLink3D;
                ImGui::DragFloat3("Start offset", &link.startOffset.x, 0.05f);
                ImGui::DragFloat3("End offset", &link.endOffset.x, 0.05f);
                DragInputFloat("radius", "Radius", &link.radius, 0.01f, 0.05f, 5.0f, "%.2f");
                ImGui::Checkbox("Bidirectional", &link.bidirectional);
            }
            ImGui::PopID();
        }

        if (entity->twoBoneIk) {
            ImGui::PushID("TwoBoneIk");
            const SectionMenu menu = DrawSectionHeader("Two Bone IK", true);
            if (menu.remove) {
                m_Scene.RemoveComponent(entity->id, hyko::ComponentType::TwoBoneIk);
            } else if (menu.open) {
                if (menu.reset) {
                    *entity->twoBoneIk = hyko::TwoBoneIkComponent{};
                }
                hyko::TwoBoneIkComponent& ik = *entity->twoBoneIk;
                ImGui::Checkbox("Enabled", &ik.enabled);
                EditText("##rootBone", ik.rootBone);
                ImGui::TextUnformatted("Root bone");
                EditText("##midBone", ik.midBone);
                ImGui::TextUnformatted("Mid bone");
                EditText("##tipBone", ik.tipBone);
                ImGui::TextUnformatted("Tip bone");
                ImGui::DragFloat3("Target", &ik.targetPosition.x, 0.05f);
                ImGui::DragFloat3("Hint", &ik.hintPosition.x, 0.05f);
                DragInputFloat("ikWeight", "Weight", &ik.weight, 0.01f, 0.0f, 1.0f, "%.2f");
            }
            ImGui::PopID();
        }

        if (entity->lookAtIk) {
            ImGui::PushID("LookAtIk");
            const SectionMenu menu = DrawSectionHeader("Look At IK", true);
            if (menu.remove) {
                m_Scene.RemoveComponent(entity->id, hyko::ComponentType::LookAtIk);
            } else if (menu.open) {
                if (menu.reset) {
                    *entity->lookAtIk = hyko::LookAtIkComponent{};
                }
                hyko::LookAtIkComponent& ik = *entity->lookAtIk;
                ImGui::Checkbox("Enabled", &ik.enabled);
                EditText("##lookBone", ik.bone);
                ImGui::TextUnformatted("Bone");
                ImGui::DragFloat3("Target", &ik.targetPosition.x, 0.05f);
                DragInputFloat("lookWeight", "Weight", &ik.weight, 0.01f, 0.0f, 1.0f, "%.2f");
                DragInputFloat("maxYaw", "Max yaw", &ik.maxYawDegrees, 0.5f, 0.0f, 180.0f, "%.1f");
                DragInputFloat("maxPitch", "Max pitch", &ik.maxPitchDegrees, 0.5f, 0.0f, 180.0f, "%.1f");
            }
            ImGui::PopID();
        }
}
