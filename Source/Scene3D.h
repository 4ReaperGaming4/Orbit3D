#pragma once

#include <juce_audio_processors/juce_audio_processors.h>
#include <juce_opengl/juce_opengl.h>
#include <vector>
#include <cmath>
#include <memory>

//==============================================================================
// Orbit3D - OpenGL 3D room.
//
// World convention (matches the DSP's azimuth parameter):
//   x = right, y = up, z = towards the viewer. The listener sits at the origin
//   facing -z. Positive azimuth = source to the LEFT.
//
//   x = -d * cos(el) * sin(az)
//   y =  d * sin(el)
//   z = -d * cos(el) * cos(az)
//
// Interaction:
//   drag a sphere         -> azimuth (horizontal) / elevation (vertical)
//   mouse wheel on sphere -> distance
//   drag empty space      -> orbit the camera
//   wheel on empty space  -> zoom the camera
//   double-click a sphere -> reset it to front, level, 1 m
//==============================================================================
class Scene3D : public juce::Component,
                private juce::OpenGLRenderer,
                private juce::Timer
{
public:
    explicit Scene3D (juce::AudioProcessorValueTreeState& state)
        : apvts (state)
    {
        openGLContext.setRenderer (this);
        openGLContext.setOpenGLVersionRequired (juce::OpenGLContext::openGL3_2);
        openGLContext.setContinuousRepainting (false);
        openGLContext.setComponentPaintingEnabled (true);
        openGLContext.attachTo (*this);

        setOpaque (true);
        startTimerHz (30);
    }

    ~Scene3D() override
    {
        stopTimer();
        openGLContext.detach();
    }

    //==========================================================================
    void paint (juce::Graphics& g) override
    {
        if (! fallbackMode.load())
            return;                      // the GL scene is doing the drawing

        drawFallback (g);
    }

    void resized() override {}

private:
    //==========================================================================
    struct Mesh
    {
        unsigned int vbo = 0, ibo = 0;
        int indexCount = 0;
        unsigned int mode = 0;           // GL_TRIANGLES or GL_LINES
    };

    struct SourceIds
    {
        const char* az;
        const char* el;
        const char* dist;
    };

    static constexpr SourceIds ids[2] = { { "azA", "elA", "distA" },
                                          { "azB", "elB", "distB" } };

    //==========================================================================
    // Parameter access (atomic loads, safe from the GL thread).
    float getValue (const char* id) const
    {
        if (auto* v = apvts.getRawParameterValue (id))
            return v->load();
        return 0.0f;
    }

    void setValue (const char* id, float newValue)
    {
        if (auto* p = apvts.getParameter (id))
            p->setValueNotifyingHost (p->convertTo0to1 (newValue));
    }

    void beginGesture (const char* id)
    {
        if (auto* p = apvts.getParameter (id)) p->beginChangeGesture();
    }

    void endGesture (const char* id)
    {
        if (auto* p = apvts.getParameter (id)) p->endChangeGesture();
    }

    static float wrapAzimuth (float deg)
    {
        while (deg >  180.0f) deg -= 360.0f;
        while (deg < -180.0f) deg += 360.0f;
        return deg;
    }

    void getSourcePosition (int index, float& x, float& y, float& z) const
    {
        const float az = juce::degreesToRadians (getValue (ids[index].az));
        const float el = juce::degreesToRadians (getValue (ids[index].el));
        const float d  = getValue (ids[index].dist);

        x = -d * std::cos (el) * std::sin (az);
        y =  d * std::sin (el);
        z = -d * std::cos (el) * std::cos (az);
    }

    //==========================================================================
    // Matrices.
    juce::Matrix3D<float> getProjectionMatrix() const
    {
        const float w = 0.42f;
        const float h = w * (float) juce::jmax (1, getHeight()) / (float) juce::jmax (1, getWidth());
        return juce::Matrix3D<float>::fromFrustum (-w, w, -h, h, 1.0f, 100.0f);
    }

    juce::Matrix3D<float> getViewMatrix() const
    {
        auto rotate = juce::Matrix3D<float>::rotation ({ cameraPitch, cameraYaw, 0.0f });
        auto translate = juce::Matrix3D<float>::fromTranslation ({ 0.0f, -0.3f, -cameraDistance });
        return translate * rotate;
    }

    static juce::Matrix3D<float> makeModel (float x, float y, float z, float scale)
    {
        const float m[16] =
        {
            scale, 0.0f,  0.0f,  0.0f,
            0.0f,  scale, 0.0f,  0.0f,
            0.0f,  0.0f,  scale, 0.0f,
            x,     y,     z,     1.0f
        };
        return juce::Matrix3D<float> (m);
    }

    // Maps the unit vector (0,0,-1) onto (x,y,z): used to draw the tether line.
    static juce::Matrix3D<float> makeRayModel (float x, float y, float z)
    {
        const float m[16] =
        {
            0.0f, 0.0f, 0.0f, 0.0f,
            0.0f, 0.0f, 0.0f, 0.0f,
             -x,   -y,   -z,  0.0f,
            0.0f, 0.0f, 0.0f, 1.0f
        };
        return juce::Matrix3D<float> (m);
    }

    static void transform (const juce::Matrix3D<float>& m,
                           const float in[4], float out[4])
    {
        const float* v = m.mat;          // column-major
        for (int r = 0; r < 4; ++r)
            out[r] = v[r] * in[0] + v[4 + r] * in[1] + v[8 + r] * in[2] + v[12 + r] * in[3];
    }

    bool projectToScreen (float x, float y, float z, juce::Point<float>& screen) const
    {
        const float world[4] = { x, y, z, 1.0f };
        float eye[4], clip[4];
        transform (getViewMatrix(), world, eye);
        transform (getProjectionMatrix(), eye, clip);

        if (clip[3] <= 0.0001f)
            return false;

        const float ndcX = clip[0] / clip[3];
        const float ndcY = clip[1] / clip[3];

        screen = { (ndcX * 0.5f + 0.5f) * (float) getWidth(),
                   (1.0f - (ndcY * 0.5f + 0.5f)) * (float) getHeight() };
        return true;
    }

    int hitTestSource (juce::Point<float> p) const
    {
        int best = -1;
        float bestDistance = 26.0f;      // pixels

        for (int i = 0; i < 2; ++i)
        {
            float x, y, z;
            getSourcePosition (i, x, y, z);

            juce::Point<float> screen;
            if (! projectToScreen (x, y, z, screen))
                continue;

            const float d = screen.getDistanceFrom (p);
            if (d < bestDistance)
            {
                bestDistance = d;
                best = i;
            }
        }
        return best;
    }

    //==========================================================================
    // Geometry.
    static void buildSphere (std::vector<float>& verts,
                             std::vector<unsigned int>& indices,
                             int stacks, int slices)
    {
        for (int st = 0; st <= stacks; ++st)
        {
            const float phi = juce::MathConstants<float>::pi * (float) st / (float) stacks;
            for (int sl = 0; sl <= slices; ++sl)
            {
                const float theta = juce::MathConstants<float>::twoPi * (float) sl / (float) slices;
                const float x = std::sin (phi) * std::cos (theta);
                const float y = std::cos (phi);
                const float z = std::sin (phi) * std::sin (theta);
                verts.insert (verts.end(), { x, y, z, x, y, z });
            }
        }

        for (int st = 0; st < stacks; ++st)
        {
            for (int sl = 0; sl < slices; ++sl)
            {
                const unsigned int a = (unsigned int) (st * (slices + 1) + sl);
                const unsigned int b = a + (unsigned int) (slices + 1);
                indices.insert (indices.end(), { a, b, a + 1, a + 1, b, b + 1 });
            }
        }
    }

    static void pushLine (std::vector<float>& v, std::vector<unsigned int>& i,
                          float x1, float y1, float z1,
                          float x2, float y2, float z2)
    {
        const unsigned int base = (unsigned int) (v.size() / 6);
        v.insert (v.end(), { x1, y1, z1, 0.0f, 1.0f, 0.0f });
        v.insert (v.end(), { x2, y2, z2, 0.0f, 1.0f, 0.0f });
        i.push_back (base);
        i.push_back (base + 1);
    }

    static void buildRoomLines (std::vector<float>& v, std::vector<unsigned int>& i)
    {
        const float floorY = -1.6f;
        const float half   = 4.0f;

        for (int n = -8; n <= 8; ++n)
        {
            const float t = (float) n * 0.5f;
            pushLine (v, i, t, floorY, -half, t, floorY, half);
            pushLine (v, i, -half, floorY, t, half, floorY, t);
        }

        // Horizontal distance rings at 1, 2 and 3 metres.
        for (int r = 1; r <= 3; ++r)
        {
            const float radius = (float) r;
            const int segments = 72;
            for (int s = 0; s < segments; ++s)
            {
                const float a1 = juce::MathConstants<float>::twoPi * (float) s / (float) segments;
                const float a2 = juce::MathConstants<float>::twoPi * (float) (s + 1) / (float) segments;
                pushLine (v, i,
                          radius * std::cos (a1), 0.0f, radius * std::sin (a1),
                          radius * std::cos (a2), 0.0f, radius * std::sin (a2));
            }
        }

        // Front axis marker.
        pushLine (v, i, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f, -3.4f);
    }

    static void buildRay (std::vector<float>& v, std::vector<unsigned int>& i)
    {
        pushLine (v, i, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f, -1.0f);
    }

    //==========================================================================
    // OpenGLRenderer.
    void newOpenGLContextCreated() override
    {
        using namespace juce::gl;

        auto newShader = std::make_unique<juce::OpenGLShaderProgram> (openGLContext);

        const char* vertexSource = R"(#version 150
            in vec3 position;
            in vec3 normal;
            uniform mat4 projectionMatrix;
            uniform mat4 viewMatrix;
            uniform mat4 modelMatrix;
            out vec3 vNormal;
            void main()
            {
                vNormal = normal;
                gl_Position = projectionMatrix * viewMatrix * modelMatrix * vec4 (position, 1.0);
            }
        )";

        const char* fragmentSource = R"(#version 150
            in vec3 vNormal;
            out vec4 fragColour;
            uniform vec4 colour;
            uniform float lighting;
            void main()
            {
                vec3 n = normalize (vNormal);
                vec3 lightDir = normalize (vec3 (0.35, 0.80, 0.55));
                float diffuse = max (dot (n, lightDir), 0.0);
                float shade = mix (1.0, 0.30 + 0.70 * diffuse, lighting);
                fragColour = vec4 (colour.rgb * shade, colour.a);
            }
        )";

        if (! newShader->addVertexShader (vertexSource)
            || ! newShader->addFragmentShader (fragmentSource)
            || ! newShader->link())
        {
            fallbackMode.store (true);
            return;
        }

        shader = std::move (newShader);

        uProjection = std::make_unique<juce::OpenGLShaderProgram::Uniform> (*shader, "projectionMatrix");
        uView       = std::make_unique<juce::OpenGLShaderProgram::Uniform> (*shader, "viewMatrix");
        uModel      = std::make_unique<juce::OpenGLShaderProgram::Uniform> (*shader, "modelMatrix");
        uColour     = std::make_unique<juce::OpenGLShaderProgram::Uniform> (*shader, "colour");
        uLighting   = std::make_unique<juce::OpenGLShaderProgram::Uniform> (*shader, "lighting");

        aPosition = std::make_unique<juce::OpenGLShaderProgram::Attribute> (*shader, "position");
        aNormal   = std::make_unique<juce::OpenGLShaderProgram::Attribute> (*shader, "normal");

        glGenVertexArrays (1, &vao);
        glBindVertexArray (vao);

        {
            std::vector<float> v;
            std::vector<unsigned int> i;
            buildSphere (v, i, 20, 28);
            sphereMesh = uploadMesh (v, i, GL_TRIANGLES);
        }
        {
            std::vector<float> v;
            std::vector<unsigned int> i;
            buildRoomLines (v, i);
            roomMesh = uploadMesh (v, i, GL_LINES);
        }
        {
            std::vector<float> v;
            std::vector<unsigned int> i;
            buildRay (v, i);
            rayMesh = uploadMesh (v, i, GL_LINES);
        }
    }

    Mesh uploadMesh (const std::vector<float>& verts,
                     const std::vector<unsigned int>& indices,
                     unsigned int drawMode)
    {
        using namespace juce::gl;

        Mesh mesh;
        mesh.mode = drawMode;
        mesh.indexCount = (int) indices.size();

        glGenBuffers (1, &mesh.vbo);
        glBindBuffer (GL_ARRAY_BUFFER, mesh.vbo);
        glBufferData (GL_ARRAY_BUFFER,
                      (GLsizeiptr) (verts.size() * sizeof (float)),
                      verts.data(), GL_STATIC_DRAW);

        glGenBuffers (1, &mesh.ibo);
        glBindBuffer (GL_ELEMENT_ARRAY_BUFFER, mesh.ibo);
        glBufferData (GL_ELEMENT_ARRAY_BUFFER,
                      (GLsizeiptr) (indices.size() * sizeof (unsigned int)),
                      indices.data(), GL_STATIC_DRAW);

        return mesh;
    }

    void openGLContextClosing() override
    {
        using namespace juce::gl;

        for (auto* mesh : { &sphereMesh, &roomMesh, &rayMesh })
        {
            if (mesh->vbo != 0) glDeleteBuffers (1, &mesh->vbo);
            if (mesh->ibo != 0) glDeleteBuffers (1, &mesh->ibo);
            mesh->vbo = mesh->ibo = 0;
            mesh->indexCount = 0;
        }

        if (vao != 0)
        {
            glDeleteVertexArrays (1, &vao);
            vao = 0;
        }

        uProjection.reset();
        uView.reset();
        uModel.reset();
        uColour.reset();
        uLighting.reset();
        aPosition.reset();
        aNormal.reset();
        shader.reset();
    }

    void drawMesh (const Mesh& mesh, const juce::Matrix3D<float>& model,
                   juce::Colour colour, bool lit)
    {
        using namespace juce::gl;

        if (mesh.indexCount == 0 || shader == nullptr)
            return;

        if (uModel != nullptr)    uModel->setMatrix4 (model.mat, 1, false);
        if (uColour != nullptr)   uColour->set (colour.getFloatRed(), colour.getFloatGreen(),
                                                colour.getFloatBlue(), colour.getFloatAlpha());
        if (uLighting != nullptr) uLighting->set (lit ? 1.0f : 0.0f);

        glBindBuffer (GL_ARRAY_BUFFER, mesh.vbo);
        glBindBuffer (GL_ELEMENT_ARRAY_BUFFER, mesh.ibo);

        const GLsizei stride = (GLsizei) (6 * sizeof (float));

        if (aPosition != nullptr)
        {
            glVertexAttribPointer (aPosition->attributeID, 3, GL_FLOAT, GL_FALSE, stride, nullptr);
            glEnableVertexAttribArray (aPosition->attributeID);
        }
        if (aNormal != nullptr)
        {
            glVertexAttribPointer (aNormal->attributeID, 3, GL_FLOAT, GL_FALSE, stride,
                                   (const void*) (3 * sizeof (float)));
            glEnableVertexAttribArray (aNormal->attributeID);
        }

        glDrawElements (mesh.mode, (GLsizei) mesh.indexCount, GL_UNSIGNED_INT, nullptr);

        if (aPosition != nullptr) glDisableVertexAttribArray (aPosition->attributeID);
        if (aNormal != nullptr)   glDisableVertexAttribArray (aNormal->attributeID);
    }

    void renderOpenGL() override
    {
        using namespace juce::gl;

        if (fallbackMode.load() || shader == nullptr)
        {
            juce::OpenGLHelpers::clear (juce::Colour (0xff0b0f18));
            return;
        }

        const float renderScale = (float) openGLContext.getRenderingScale();

        juce::OpenGLHelpers::clear (juce::Colour (0xff0b0f18));
        glEnable (GL_DEPTH_TEST);
        glDepthFunc (GL_LESS);
        glEnable (GL_BLEND);
        glBlendFunc (GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA);
        glViewport (0, 0,
                    juce::roundToInt (renderScale * (float) getWidth()),
                    juce::roundToInt (renderScale * (float) getHeight()));

        shader->use();
        glBindVertexArray (vao);

        auto projection = getProjectionMatrix();
        auto view = getViewMatrix();
        if (uProjection != nullptr) uProjection->setMatrix4 (projection.mat, 1, false);
        if (uView != nullptr)       uView->setMatrix4 (view.mat, 1, false);

        // Room: floor grid, distance rings, front axis.
        drawMesh (roomMesh, makeModel (0.0f, 0.0f, 0.0f, 1.0f),
                  juce::Colour (0xff24406a), false);

        // Listener head and nose (shows which way the listener faces).
        drawMesh (sphereMesh, makeModel (0.0f, 0.0f, 0.0f, 0.34f),
                  juce::Colour (0xffb9c6da), true);
        drawMesh (sphereMesh, makeModel (0.0f, -0.02f, -0.33f, 0.10f),
                  juce::Colour (0xff8c9bb3), true);

        const juce::Colour sourceColours[2] = { juce::Colour (0xff32d6ff),
                                                juce::Colour (0xffff7a3c) };

        const int hovered = hoverSource.load();
        const int dragged = dragSource;

        for (int i = 0; i < 2; ++i)
        {
            float x, y, z;
            getSourcePosition (i, x, y, z);

            auto colour = sourceColours[i];
            const bool highlighted = (i == hovered || i == dragged);

            // Tether from the listener to the source.
            drawMesh (rayMesh, makeRayModel (x, y, z), colour.withAlpha (0.45f), false);

            // Floor shadow marker directly under the source.
            drawMesh (sphereMesh, makeModel (x, -1.6f, z, 0.05f),
                      colour.withAlpha (0.35f), false);

            // The source itself: nearer sources look bigger.
            const float distance = juce::jmax (0.2f, getValue (ids[i].dist));
            const float radius = juce::jlimit (0.08f, 0.30f, 0.26f / std::sqrt (distance));
            drawMesh (sphereMesh, makeModel (x, y, z, radius),
                      highlighted ? colour.brighter (0.4f) : colour, true);

            if (highlighted)
                drawMesh (sphereMesh, makeModel (x, y, z, radius * 1.45f),
                          colour.withAlpha (0.18f), false);
        }

        glBindVertexArray (0);
        glDisable (GL_DEPTH_TEST);
    }

    //==========================================================================
    void timerCallback() override
    {
        if (fallbackMode.load())
        {
            if (openGLContext.isAttached())
                openGLContext.detach();

            repaint();
            return;
        }

        openGLContext.triggerRepaint();
    }

    //==========================================================================
    // Mouse interaction.
    void mouseMove (const juce::MouseEvent& e) override
    {
        const int hit = hitTestSource (e.position);
        if (hit != hoverSource.load())
        {
            hoverSource.store (hit);
            setMouseCursor (hit >= 0 ? juce::MouseCursor::DraggingHandCursor
                                     : juce::MouseCursor::NormalCursor);
            if (fallbackMode.load())
                repaint();
        }
    }

    void mouseExit (const juce::MouseEvent&) override
    {
        hoverSource.store (-1);
        if (fallbackMode.load())
            repaint();
    }

    void mouseDown (const juce::MouseEvent& e) override
    {
        lastDragPosition = e.position;
        dragSource = hitTestSource (e.position);

        if (dragSource >= 0)
        {
            beginGesture (ids[dragSource].az);
            beginGesture (ids[dragSource].el);
        }
    }

    void mouseDrag (const juce::MouseEvent& e) override
    {
        const auto delta = e.position - lastDragPosition;
        lastDragPosition = e.position;

        if (dragSource >= 0)
        {
            // Flip the horizontal sense when the camera has swung behind the listener.
            const float facing = (std::cos (cameraYaw) >= 0.0f) ? 1.0f : -1.0f;

            const float az = wrapAzimuth (getValue (ids[dragSource].az) - delta.x * 0.45f * facing);
            const float el = juce::jlimit (-40.0f, 90.0f,
                                           getValue (ids[dragSource].el) - delta.y * 0.40f);

            setValue (ids[dragSource].az, az);
            setValue (ids[dragSource].el, el);
        }
        else
        {
            cameraYaw   += delta.x * 0.01f;
            cameraPitch = juce::jlimit (-1.2f, 1.2f, cameraPitch + delta.y * 0.01f);
        }

        if (fallbackMode.load())
            repaint();
    }

    void mouseUp (const juce::MouseEvent&) override
    {
        if (dragSource >= 0)
        {
            endGesture (ids[dragSource].az);
            endGesture (ids[dragSource].el);
            dragSource = -1;
        }
    }

    void mouseDoubleClick (const juce::MouseEvent& e) override
    {
        const int hit = hitTestSource (e.position);
        if (hit < 0)
            return;

        for (auto* id : { ids[hit].az, ids[hit].el, ids[hit].dist })
            beginGesture (id);

        setValue (ids[hit].az, 0.0f);
        setValue (ids[hit].el, 0.0f);
        setValue (ids[hit].dist, 1.0f);

        for (auto* id : { ids[hit].az, ids[hit].el, ids[hit].dist })
            endGesture (id);
    }

    void mouseWheelMove (const juce::MouseEvent& e,
                         const juce::MouseWheelDetails& wheel) override
    {
        const int hit = hitTestSource (e.position);

        if (hit >= 0)
        {
            const float current = getValue (ids[hit].dist);
            const float updated = juce::jlimit (0.2f, 10.0f,
                                                current * std::exp (-wheel.deltaY * 1.2f));
            beginGesture (ids[hit].dist);
            setValue (ids[hit].dist, updated);
            endGesture (ids[hit].dist);
        }
        else
        {
            cameraDistance = juce::jlimit (3.5f, 26.0f,
                                           cameraDistance - wheel.deltaY * 2.5f);
        }

        if (fallbackMode.load())
            repaint();
    }

    //==========================================================================
    // 2D fallback (used only when the GPU cannot compile the shader).
    void drawFallback (juce::Graphics& g)
    {
        auto bounds = getLocalBounds().toFloat();
        g.fillAll (juce::Colour (0xff0b0f18));

        const auto centre = bounds.getCentre();
        const float maxRadius = juce::jmin (bounds.getWidth(), bounds.getHeight()) * 0.42f;

        g.setColour (juce::Colour (0xff24406a));
        for (int r = 1; r <= 3; ++r)
        {
            const float radius = maxRadius * (float) r / 3.0f;
            g.drawEllipse (centre.x - radius, centre.y - radius, radius * 2.0f, radius * 2.0f, 1.0f);
        }
        g.drawLine (centre.x, centre.y - maxRadius, centre.x, centre.y + maxRadius, 1.0f);
        g.drawLine (centre.x - maxRadius, centre.y, centre.x + maxRadius, centre.y, 1.0f);

        g.setColour (juce::Colour (0xffb9c6da));
        g.fillEllipse (centre.x - 9.0f, centre.y - 9.0f, 18.0f, 18.0f);

        g.setFont (juce::FontOptions (12.0f));
        g.setColour (juce::Colour (0xff6f7f99));
        g.drawText ("FRONT", (int) centre.x - 40, (int) (centre.y - maxRadius) - 22, 80, 18,
                    juce::Justification::centred);
        g.drawText ("3D view unavailable on this GPU - using 2D map",
                    getLocalBounds().removeFromBottom (24), juce::Justification::centred);

        const juce::Colour sourceColours[2] = { juce::Colour (0xff32d6ff),
                                                juce::Colour (0xffff7a3c) };

        for (int i = 0; i < 2; ++i)
        {
            const float az = juce::degreesToRadians (getValue (ids[i].az));
            const float el = getValue (ids[i].el);
            const float d  = juce::jlimit (0.2f, 10.0f, getValue (ids[i].dist));
            const float radius = maxRadius * juce::jlimit (0.05f, 1.0f, d / 3.0f);

            const juce::Point<float> p { centre.x - radius * std::sin (az),
                                         centre.y - radius * std::cos (az) };

            const float dotSize = juce::jlimit (8.0f, 22.0f, 20.0f / std::sqrt (d));

            g.setColour (sourceColours[i].withAlpha (0.35f));
            g.drawLine (centre.x, centre.y, p.x, p.y, 1.0f);
            g.setColour (sourceColours[i]);
            g.fillEllipse (p.x - dotSize * 0.5f, p.y - dotSize * 0.5f, dotSize, dotSize);
            g.setFont (juce::FontOptions (11.0f));
            g.drawText (juce::String (i == 0 ? "A " : "B ") + juce::String (el, 0) + juce::String ("°"),
                        (int) p.x - 24, (int) p.y + 10, 48, 14, juce::Justification::centred);
        }
    }

    //==========================================================================
    juce::AudioProcessorValueTreeState& apvts;
    juce::OpenGLContext openGLContext;

    std::unique_ptr<juce::OpenGLShaderProgram> shader;
    std::unique_ptr<juce::OpenGLShaderProgram::Uniform> uProjection, uView, uModel, uColour, uLighting;
    std::unique_ptr<juce::OpenGLShaderProgram::Attribute> aPosition, aNormal;

    unsigned int vao = 0;
    Mesh sphereMesh, roomMesh, rayMesh;

    float cameraYaw = 0.0f;
    float cameraPitch = 0.28f;
    float cameraDistance = 9.0f;

    juce::Point<float> lastDragPosition;
    int dragSource = -1;
    std::atomic<int> hoverSource { -1 };
    std::atomic<bool> fallbackMode { false };

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (Scene3D)
};
