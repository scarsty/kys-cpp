#pragma once
#include "MainScene.h"
#include "PaperSky.h"

class MainScenePaper : public MainScene
{
public:
    MainScenePaper();

    virtual void draw() override;
    virtual void dealEvent(EngineEvent& e) override;
    void updateFrame() override;
    virtual void onEntrance() override;

protected:
    bool usesSmoothWalking() const override { return false; }

private:
    void updateCameraFromInput();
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

    Pointf camera_pos_ = { 0, 0, 500 };
    Pointf camera_focus_ = { 0, 0, 0 };
    float camera_yaw_ = 0.0f;
    float camera_distance_ = 450.0f;
    float camera_height_ = 150.0f;
    Color ambient_color_{ 255, 255, 255, 255 };
    PaperSky paper_sky_;
};
