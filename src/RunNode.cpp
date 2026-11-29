#include "RunNode.h"
#include "UiSession.h"
#include "Font.h"
#include "GameUtil.h"
#include "McpServer.h"

double RunNode::global_prev_present_ticks_ = 0;
int RunNode::render_message_ = 0;
int RunNode::getShowTimes()
{
    return static_cast<int>(UiLoop::current().animationFrame());
}

void RunNode::onWindowResized()
{
    for (auto& child : childs_)
    {
        if (child)
        {
            child->onWindowResized();
        }
    }
}

//添加子节点
void RunNode::addChild(std::shared_ptr<RunNode> element)
{
    element->setTag(childs_.size());
    childs_.push_back(element);
}

//添加节点并同时设置子节点的位置
void RunNode::addChild(std::shared_ptr<RunNode> element, int x, int y)
{
    addChild(element);
    element->setPosition(x_ + x, y_ + y);
}

//移除某个节点
void RunNode::removeChild(std::shared_ptr<RunNode> element)
{
    for (int i = 0; i < childs_.size(); i++)
    {
        if (childs_[i] == element)
        {
            childs_.erase(childs_.begin() + i);
            break;
        }
    }
}

//清除子节点
void RunNode::clearChilds()
{
    childs_.clear();
}

//设置位置，会改变子节点的位置
void RunNode::setPosition(int x, int y)
{
    for (auto c : childs_)
    {
        c->setPosition(c->x_ + x - x_, c->y_ + y - y_);
    }
    x_ = x;
    y_ = y;
}

void RunNode::setAllChildState(int s)
{
    for (auto c : childs_)
    {
        c->state_ = s;
    }
}

void RunNode::setAllChildVisible(bool v)
{
    for (auto c : childs_)
    {
        c->visible_ = v;
    }
}

int RunNode::findNextVisibleChild(int i0, Direct direct)
{
    if (direct == DIrectNone || childs_.size() == 0)
    {
        return i0;
    }
    auto current = getChild(i0);

    double min1 = 9999, min2 = 9999 * 10;
    int i1 = i0;
    int wrap_index = i0;
    int wrap_distance = -1;
    int wrap_offset = 999999;
    //1表示平行于按键方向上的距离，2表示垂直于按键方向上的距离
    for (int i = 0; i < childs_.size(); i++)
    {
        if (i == i0 || childs_[i]->visible_ == false)
        {
            continue;
        }
        auto c = childs_[i];
        int dis1, dis2;
        double deg;
        switch (direct)
        {
        case DirectLeft:
            dis1 = current->x_ - c->x_;
            dis2 = abs(c->y_ - current->y_);
            break;
        case DirectUp:
            dis1 = current->y_ - c->y_;
            dis2 = abs(c->x_ - current->x_);
            break;
        case DirectRight:
            dis1 = c->x_ - current->x_;
            dis2 = abs(c->y_ - current->y_);
            break;
        case DirectDown:
            dis1 = c->y_ - current->y_;
            dis2 = abs(c->x_ - current->x_);
            break;
        default:
            break;
        }
        if (dis1 == 0)
        {
            continue;
        }
        if (dis1 < 0)
        {
            int opposite_distance = -dis1;
            if (opposite_distance > wrap_distance
                || (opposite_distance == wrap_distance && dis2 < wrap_offset))
            {
                wrap_distance = opposite_distance;
                wrap_offset = dis2;
                wrap_index = i;
            }
            continue;
        }
        deg = atan2(dis2, dis1) * 180 / M_PI;
        //LOG("{} {} {} \n", dis1, dis2, deg);
        if (dis1 < min1 && deg < 15)
        {
            min1 = dis1;
            i1 = i;
        }
        if (dis1 + deg * 20 < min2)
        {
            min2 = dis1 + deg * 20;
            i1 = i;
        }
    }
    if (i1 != i0) { return i1; }
    return wrap_index;
}

int RunNode::findFristVisibleChild()
{
    for (int i = 0; i < childs_.size(); i++)
    {
        if (childs_[i]->visible_)
        {
            return i;
        }
    }
    return -1;
}

void RunNode::forceActiveChild()
{
    for (int i = 0; i < childs_.size(); i++)
    {
        childs_[i]->setState(NodeNormal);
        if (i == active_child_)
        {
            childs_[i]->setState(NodePass);
        }
    }
}

//检测
void RunNode::checkActiveToResult()
{
    result_ = -1;
    int r = checkChildState();
    if (r == active_child_)
    {
        result_ = active_child_;
    }
}

void RunNode::checkFrame()
{
    if (stay_frame_ > 0 && current_frame_ >= stay_frame_)
    {
        setExit(true);
    }
}

bool RunNode::isPressOK(EngineEvent& e)
{
    bool ret = (e.type == EVENT_KEY_UP && (e.key.key == K_RETURN || e.key.key == K_SPACE))
        || (e.type == EVENT_MOUSE_BUTTON_UP && e.button.button == BUTTON_LEFT)
        || (e.type == EVENT_GAMEPAD_BUTTON_UP && e.gbutton.button == GAMEPAD_BUTTON_SOUTH);
    return ret;
}

bool RunNode::isPressCancel(EngineEvent& e)
{
    bool ret = (e.type == EVENT_KEY_UP && e.key.key == K_ESCAPE)
        || (e.type == EVENT_MOUSE_BUTTON_UP && e.button.button == BUTTON_RIGHT)
        || (e.type == EVENT_GAMEPAD_BUTTON_UP && e.gbutton.button == GAMEPAD_BUTTON_EAST);
    return ret;
}

//画出自身和子节点
void RunNode::drawSelfChilds()
{
    if (visible_)
    {
        if (dark_)
        {
            //画上一层半透明黑，用于某些UI
            Engine::getInstance()->fillColor({ 0, 0, 0, 128 }, 0, 0, -1, -1);
        }
        draw();
        for (auto c : childs_)
        {
            if (c->visible_)
            {
                c->drawSelfChilds();
            }
        }
    }
}

//处理自身的事件响应
//只处理当前的节点和当前节点的子节点，检测鼠标是否在范围内
//注意全屏类的节点要一直接受事件
void RunNode::routeInput(EngineEvent& event, UiActions& actions, UiFlow& ui)
{
    if (!visible_ && !full_window_) { state_ = NodeNormal; return; }
    // A synchronous selection change may replace controls during dispatch.
    const auto children = childs_;
    for (auto it = children.rbegin(); it != children.rend(); ++it)
        (*it)->routeInput(event, actions, ui);
    checkSelfState(event);
    const int active = checkChildState();
    if (active >= 0) active_child_ = active;
    if (!deal_event_) return;
    onInput(event, actions);
    if (isPressOK(event)) onConfirm(actions, ui);
    if (isPressCancel(event)) onPressedCancel();
}

void RunNode::tickControls(UiActions& actions)
{
    if (!visible_ && !full_window_) return;
    const auto children = childs_;
    for (auto it = children.rbegin(); it != children.rend(); ++it)
        (*it)->tickControls(actions);
    const int active = checkChildState();
    if (active >= 0) active_child_ = active;
    if (deal_event_) onTick(actions);
}

void RunNode::backRunSelfChilds(std::uint64_t tick)
{
    if (lastUpdate_ == tick) return;
    lastUpdate_ = tick;
    for (const auto& child : childs_) child->backRunSelfChilds(tick);
    std::erase_if(childs_, [](const auto& child)
    {
        return child->stay_frame_ > 0 && child->current_frame_ > child->stay_frame_;
    });
    backRun();
    current_frame_++;    //此处统计帧数
}

//检测事件

//获取子节点的状态
int RunNode::checkChildState()
{
    int r = -1;
    for (int i = 0; i < getChildCount(); i++)
    {
        if (getChild(i)->getState() != NodeNormal)
        {
            r = i;
        }
    }
    return r;
}

void RunNode::checkSelfState(EngineEvent& e)
{
    //检测鼠标经过，按下等状态
    //BP_MOUSEMOTION似乎有些问题，待查
    //LOG("{} ", e.type);
    if (e.type == EVENT_MOUSE_MOTION)
    {
        if (inSide(e.motion.x, e.motion.y))
        {
            state_ = NodePass;
        }
        else
        {
            state_ = NodeNormal;
        }
    }
    if ((e.type == EVENT_MOUSE_BUTTON_DOWN || e.type == EVENT_MOUSE_BUTTON_UP) && e.button.button == BUTTON_LEFT)
    {
        if (inSide(e.button.x, e.button.y))
        {
            state_ = NodePress;
        }
        else
        {
            state_ = NodeNormal;
        }
    }
    if ((e.type == EVENT_KEY_DOWN || e.type == EVENT_KEY_UP) && (e.key.key == K_RETURN || e.key.key == K_SPACE))
    {
        //按下键盘的空格或者回车时，将pass的按键改为press
        if (state_ == NodePass)
        {
            state_ = NodePress;
        }
    }
    if ((e.type == EVENT_GAMEPAD_BUTTON_DOWN || e.type == EVENT_GAMEPAD_BUTTON_UP) && e.gbutton.button == GAMEPAD_BUTTON_SOUTH)
    {
        //int x, y;
        //Engine::getInstance()->getMouseState(x, y);
        if (state_ == NodePass)
        {
            state_ = NodePress;
        }
    }
}

void RunNode::present()
{
    auto t = Engine::getTicks() - global_prev_present_ticks_;
    auto e = Engine::getInstance();
    if (render_message_)
    {
        int w = e->getPresentWidth();
        int h = e->getPresentHeight();
        Font::getInstance()->draw(std::format("Render one frame in {:.3f} ms", t), 20, w - 300, h - 60);
        Font::getInstance()->draw(std::format("Render texture time is {}", Engine::getInstance()->getRenderTimes()), 20, w - 300, h - 35);
        e->resetRenderTimes();
    }
    e->resetRenderTarget();
    e->fillColor({ 0, 0, 0, 255 }, 0, 0, -1, -1, BLENDMODE_NONE);
    e->renderMainTextureToWindow();
    Font::getInstance()->executeDrawCalls();
    McpServer::instance().captureFrame();
    e->renderPresent();
    e->setRenderMainTexture();
    global_prev_present_ticks_ = Engine::getTicks();
}
