#pragma once
#include "MainScene.h"
#include "PaperSky.h"

class MainScenePaper : public MainScene
{
public:
    MainScenePaper();

    virtual void draw() override;
    void onInput(EngineEvent& e, UiActions& actions) override;
    UiTask<void> advance() override;
    void walkToPointer(int mx, int my);
    virtual UiTask<void> onEntrance() override;

protected:
    bool usesSmoothWalking() const override { return false; }

private:
    static constexpr float CameraRotateStep = 0.06f;
    static constexpr float CameraHeightStep = 8.0f;
    static constexpr float ControllerCameraRotateSpeed = 0.035f;
    static constexpr float CameraZoomStep = 24.0f;
    static constexpr float CameraMinDistance = 220.0f;
    static constexpr float CameraMaxDistance = 900.0f;
    Pointf pos45To90(int x, int y) const;
    bool inCameraFront(const std::vector<Pointf>& points);
    bool isMountainTexture(int pic) const;
    void renderTexture3D(Texture* texture, const std::vector<Pointf>& world, const std::vector<FPoint>& src, Color color);
    void renderGroundPatch3D(Texture* texture, float world_x0, float world_y0, float world_x1, float world_y1, float src_w, float src_h, int mesh_x, int mesh_y);

    Pointf camera_pos_ = { 0, 0, 500 };
    Pointf camera_focus_ = { 0, 0, 0 };
    float camera_yaw_ = 0.0f;
    float camera_distance_ = 450.0f;
    float camera_height_ = 150.0f;
    Color ambient_color_{ 255, 255, 255, 255 };
    PaperSky paper_sky_;
};
