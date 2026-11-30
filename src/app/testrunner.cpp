// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2025-2026 Bitcrush QA FlexCo
//
// This file is part of instaprobe.
#include "testrunner.h"

#include <limits>

#include <QLineF>
#include <QPointer>
#include <QTimer>

#include <cmath>

#include "headcamera.h"
#include "logmodel.h"
#include "machinesettings.h"
#include "testpointmodel.h"
#include "teststepmodel.h"

using namespace instaprobe;

namespace {

double distanceToSegment(QPointF p, QPointF a, QPointF b)
{
    const QPointF ab = b - a;
    const double len2 = ab.x() * ab.x() + ab.y() * ab.y();
    if (len2 <= 0)
        return QLineF(p, a).length();
    const double t = std::clamp(((p.x() - a.x()) * ab.x() + (p.y() - a.y()) * ab.y()) / len2, 0.0, 1.0);
    return QLineF(p, a + ab * t).length();
}

using Task = std::function<void(Machine::Done)>;

// Run asynchronous tasks one after another, stopping at the first failure.
void runChain(std::shared_ptr<QVector<Task>> tasks, int i, Machine::Done done)
{
    if (i >= tasks->size()) {
        done(true, {});
        return;
    }
    (*tasks)[i]([tasks, i, done](bool ok, const QString &err) {
        if (!ok) {
            done(false, err);
            return;
        }
        runChain(tasks, i + 1, done);
    });
}

}  // namespace

struct TestRunner::StepRun {
    int row = -1;
    TestStep step;
    QPointF correction[2];
    double value = NAN;
};

TestRunner::TestRunner(Context context, QObject *parent) : QObject(parent), m_ctx(std::move(context)) {}

void TestRunner::log(int level, const QString &text) const
{
    if (m_ctx.log)
        m_ctx.log(level, text);
}

void TestRunner::setMode(int mode)
{
    if (m_running || mode == m_mode)
        return;
    m_mode = mode;
    emit modeChanged();
}

void TestRunner::setSerialNumber(const QString &s)
{
    if (s == m_serial)
        return;
    m_serial = s;
    emit serialNumberChanged();
}

double TestRunner::progress() const
{
    return m_total > 0 ? double(m_pass + m_fail + m_error) / double(m_total) : 0.0;
}

double TestRunner::elapsed() const
{
    return (m_running && m_clock.isValid() ? m_elapsedMs + m_clock.elapsed() : m_elapsedMs) / 1000.0;
}

int TestRunner::nextRunnable(int from) const
{
    const TestStepList &steps = m_ctx.steps->steps();
    for (int i = std::max(0, from); i < steps.size(); ++i)
        if (steps[i].enabled && steps[i].isPlanned())
            return i;
    return -1;
}

int TestRunner::previousRunnable(int from) const
{
    const TestStepList &steps = m_ctx.steps->steps();
    for (int i = std::min(from, int(steps.size()) - 1); i >= 0; --i)
        if (steps[i].enabled && steps[i].isPlanned())
            return i;
    return -1;
}

void TestRunner::recount()
{
    m_pass = m_fail = m_error = m_total = 0;
    for (const TestStep &s : m_ctx.steps->steps()) {
        if (!s.enabled || !s.isPlanned())
            continue;
        ++m_total;
        m_pass += s.status == StepStatus::Pass;
        m_fail += s.status == StepStatus::Fail;
        m_error += s.status == StepStatus::Error;
    }
    emit progressChanged();
}

void TestRunner::start()
{
    if (m_running) {
        resume();
        return;
    }
    if (!m_ctx.machine->connected()) {
        log(LogModel::Error, tr("Connect to the machine (or the simulator) first"));
        return;
    }
    if (nextRunnable(0) < 0) {
        log(LogModel::Warning, tr("No executable test steps; import test points and generate tests"));
        return;
    }
    m_ctx.steps->resetResults();
    m_running = true;
    m_paused = false;
    m_stopRequested = false;
    m_single = false;
    m_verdict.clear();
    m_index = nextRunnable(0);
    m_elapsedMs = 0;
    m_clock.start();
    recount();
    log(LogModel::Info, tr("%1 started%2: %3 steps")
                            .arg(m_mode == Learn ? tr("Learning") : tr("Test"),
                                 m_serial.isEmpty() ? QString() : QStringLiteral(" (%1)").arg(m_serial))
                            .arg(m_total));
    emit stateChanged();
    homeThen([this] { next(); });
}

void TestRunner::homeThen(std::function<void()> then)
{
    if (m_ctx.machine->allHomed()) {
        then();
        return;
    }
    // The controller refuses to move unreferenced axes.
    m_stepActive = true;
    QPointer<TestRunner> self(this);
    m_ctx.machine->homeUnhomed([self, then](bool ok, const QString &err) {
        if (!self)
            return;
        self->m_stepActive = false;
        if (!ok) {
            self->log(LogModel::Error, tr("Homing failed: %1").arg(err));
            self->finish(QStringLiteral("ABORTED"));
            return;
        }
        then();
    });
}

void TestRunner::pause()
{
    if (!m_running || m_paused)
        return;
    m_paused = true;
    emit stateChanged();
}

void TestRunner::resume()
{
    if (!m_running || !m_paused)
        return;
    m_paused = false;
    emit stateChanged();
    if (!m_stepActive)
        next();
}

void TestRunner::stop()
{
    if (!m_running)
        return;
    m_stopRequested = true;
    if (!m_stepActive)
        finish(QStringLiteral("ABORTED"));
}

void TestRunner::skip()
{
    if (!m_running || m_stepActive || m_index < 0)
        return;
    TestStep s = m_ctx.steps->step(m_index);
    s.status = StepStatus::Skipped;
    s.message = tr("skipped by operator");
    m_ctx.steps->updateStep(m_index, s);
    m_index = nextRunnable(m_index + 1);
    recount();
    if (m_index < 0)
        finish(m_fail + m_error > 0 ? QStringLiteral("FAIL") : QStringLiteral("PASS"));
}

void TestRunner::back()
{
    if (!m_running || m_stepActive)
        return;
    const int prev = previousRunnable((m_index < 0 ? int(m_ctx.steps->count()) : m_index) - 1);
    if (prev >= 0) {
        m_index = prev;
        emit progressChanged();
    }
}

void TestRunner::runSingle(int row)
{
    if (m_running || row < 0 || row >= m_ctx.steps->count())
        return;
    const TestStep &s = m_ctx.steps->step(row);
    if (!s.isPlanned()) {
        log(LogModel::Warning, tr("Step '%1' has no head assignment: %2").arg(s.name, s.message));
        return;
    }
    if (!m_ctx.machine->connected()) {
        log(LogModel::Error, tr("Not connected"));
        return;
    }
    m_running = true;
    m_single = true;
    m_paused = false;
    m_stopRequested = false;
    m_index = row;
    m_clock.start();
    emit stateChanged();
    homeThen([this, row] {
        if (!m_running)
            return;  // homing failed and finished the run
        m_stepActive = true;
        execute(row, [this] {
            m_stepActive = false;
            m_running = false;
            m_single = false;
            m_elapsedMs += m_clock.elapsed();
            recount();
            emit stateChanged();
        });
    });
}

void TestRunner::next()
{
    if (!m_running || m_stepActive)
        return;
    if (m_stopRequested) {
        finish(QStringLiteral("ABORTED"));
        return;
    }
    if (m_paused)
        return;
    if (!m_ctx.machine->connected()) {
        log(LogModel::Error, tr("Machine disconnected, test aborted"));
        finish(QStringLiteral("ABORTED"));
        return;
    }
    m_index = nextRunnable(m_index);
    if (m_index < 0) {
        finish(m_fail + m_error > 0 ? QStringLiteral("FAIL") : QStringLiteral("PASS"));
        return;
    }
    emit progressChanged();
    m_stepActive = true;
    QPointer<TestRunner> self(this);
    execute(m_index, [self] {
        if (!self)
            return;
        self->m_stepActive = false;
        self->m_index++;
        self->recount();
        // Yield to the event loop between steps.
        QTimer::singleShot(0, self, [self] {
            if (self)
                self->next();
        });
    });
}

void TestRunner::finish(const QString &verdict)
{
    // Leave all probes up, whatever happened.
    raiseAll([](bool, const QString &) {});
    m_running = false;
    m_paused = false;
    m_stepActive = false;
    m_elapsedMs += m_clock.isValid() ? m_clock.elapsed() : 0;
    m_clock.invalidate();
    m_verdict = m_mode == Learn && verdict != QLatin1String("ABORTED") ? QStringLiteral("LEARNED") : verdict;
    recount();
    log(verdict == QLatin1String("PASS") ? LogModel::Info : LogModel::Warning,
        tr("%1: %2 pass, %3 fail, %4 error in %5 s")
            .arg(m_verdict)
            .arg(m_pass)
            .arg(m_fail)
            .arg(m_error)
            .arg(elapsed(), 0, 'f', 1));
    emit stateChanged();
    emit finished(m_verdict);
}

void TestRunner::raiseAll(Done done)
{
    auto tasks = std::make_shared<QVector<Task>>();
    for (int h = 0; h < m_ctx.settings->headCount(); ++h) {
        HeadState *hs = m_ctx.machine->head(h);
        if (hs && hs->probeDown())
            tasks->append([this, h](Done d) { m_ctx.machine->probe(h, false, d); });
    }
    runChain(tasks, 0, done);
}

void TestRunner::parkBlockers(int head, int partner, QPointF from, QPointF to, Done done)
{
    const MachineConfig &mc = m_ctx.settings->config();
    auto tasks = std::make_shared<QVector<Task>>();
    for (int g = 0; g < mc.headCount; ++g) {
        if (g == head || g == partner)
            continue;
        const QPointF p = m_ctx.machine->head(g)->pos();
        if (distanceToSegment(p, from, to) >= mc.headClearance)
            continue;
        if (QLineF(p, mc.heads[g].home).length() < 0.5)
            continue;  // already parked; the configuration must keep homes clear
        tasks->append([this, g, mc](Done d) {
            log(LogModel::Info, tr("Parking %1 to clear the path").arg(mc.heads[g].name));
            m_ctx.machine->homeHead(g, d);
        });
    }
    runChain(tasks, 0, done);
}

void TestRunner::approach(const std::shared_ptr<StepRun> &run, int head, int point, int partner, Done done)
{
    const MachineConfig &mc = m_ctx.settings->config();
    const TestPoint &tp = m_ctx.points->points()[point];
    const QPointF nominal = m_ctx.transform().map(tp.position);
    const HeadConfig &hc = mc.heads[head];
    const int slot = head == run->step.headA ? 0 : 1;

    HeadCamera *cam = m_ctx.camera ? m_ctx.camera(head) : nullptr;
    const QPointF cameraPos = nominal - hc.cameraOffset;
    const bool useVision = mc.visionCorrection && cam && mc.canReach(head, cameraPos);
    if (mc.visionCorrection && cam && !useVision)
        log(LogModel::Warning, tr("%1: camera cannot reach %2, probing without correction").arg(hc.name, tp.label));

    auto tasks = std::make_shared<QVector<Task>>();
    auto target = std::make_shared<QPointF>(nominal);

    // A correction of half the distance to the nearest test pad on the same
    // side or more is ambiguous: the camera may be looking at the neighbour.
    double neighbour = std::numeric_limits<double>::infinity();
    QString neighbourLabel;
    const TestPointList &all = m_ctx.points->points();
    for (int i = 0; i < all.size(); ++i) {
        const TestPoint &o = all[i];
        if (i == point || !(o.throughHole || tp.throughHole || o.side == tp.side))
            continue;
        const double d = QLineF(o.position, tp.position).length();
        if (d > 1e-6 && d < neighbour) {
            neighbour = d;
            neighbourLabel = o.label;
        }
    }
    const double limit = std::min(mc.maxVisionCorrection, neighbour / 2.0);

    if (useVision) {
        tasks->append([this, head, partner, cameraPos](Done d) {
            parkBlockers(head, partner, m_ctx.machine->head(head)->pos(), cameraPos, d);
        });
        tasks->append([this, head, cameraPos](Done d) { m_ctx.machine->moveHead(head, cameraPos, d); });
        tasks->append([cam, hc, tp, target, run, slot, mc, limit, neighbourLabel](Done d) {
            cam->setCalibration(hc.mmPerPixel, hc.cameraRotationDeg);
            cam->setExpectedPadSize(tp.padSize);
            cam->detectAfter(mc.settleMs, [d, target, run, slot, mc, tp, limit, neighbourLabel](bool found, QPointF offset) {
                if (!found) {
                    d(false, QStringLiteral("camera found no pad at %1").arg(tp.label));
                    return;
                }
                const double len = QLineF(QPointF(), offset).length();
                if (len > mc.maxVisionCorrection) {
                    d(false, QStringLiteral("pad %1 is %2 mm off (limit %3 mm), check alignment")
                                 .arg(tp.label)
                                 .arg(len, 0, 'f', 2)
                                 .arg(mc.maxVisionCorrection));
                    return;
                }
                if (len >= limit) {
                    d(false, QStringLiteral("pad %1 is %2 mm off, too close to %3 to tell them apart; align the board")
                                 .arg(tp.label)
                                 .arg(len, 0, 'f', 2)
                                 .arg(neighbourLabel));
                    return;
                }
                *target += offset;
                run->correction[slot] = offset;
                d(true, {});
            });
        });
    }
    tasks->append([this, head, partner, target](Done d) {
        parkBlockers(head, partner, m_ctx.machine->head(head)->pos(), *target, d);
    });
    tasks->append([this, head, target](Done d) { m_ctx.machine->moveHead(head, *target, d); });
    runChain(tasks, 0, done);
}

void TestRunner::execute(int row, std::function<void()> done)
{
    auto run = std::make_shared<StepRun>();
    run->row = row;
    run->step = m_ctx.steps->step(row);
    run->step.status = StepStatus::Running;
    run->step.message.clear();
    m_ctx.steps->updateStep(row, run->step);

    const TestStep s = run->step;
    const int headB = s.usesReference() ? -1 : s.headB;
    auto tasks = std::make_shared<QVector<Task>>();
    tasks->append([this](Done d) { raiseAll(d); });
    tasks->append([this, run, s, headB](Done d) { approach(run, s.headA, s.pointA, headB, d); });
    if (headB >= 0)
        tasks->append([this, run, s](Done d) { approach(run, s.headB, s.pointB, s.headA, d); });
    tasks->append([this, s](Done d) { m_ctx.machine->probe(s.headA, true, d); });
    if (headB >= 0)
        tasks->append([this, headB](Done d) { m_ctx.machine->probe(headB, true, d); });
    tasks->append([this, run, s, headB](Done d) {
        m_ctx.machine->measure(testKindMode(s.kind), s.headA, headB,
                               [run, d](bool ok, double v, const QString &err) {
                                   run->value = v;
                                   d(ok, err);
                               });
    });

    QPointer<TestRunner> self(this);
    runChain(tasks, 0, [self, run, done](bool ok, const QString &err) {
        if (!self)
            return;
        TestStep &st = run->step;
        if (!ok) {
            st.status = StepStatus::Error;
            st.measured = NAN;
            st.message = err;
            self->log(LogModel::Error, QStringLiteral("%1: %2").arg(st.name, err));
            if (err.contains(QLatin1String("circuit is powered")) && !self->m_stopRequested) {
                // Every further resistance/diode step would be refused as well.
                self->log(LogModel::Error, tr("The board under test is powered. Switch its supply off and "
                                              "start the test again."));
                self->m_stopRequested = true;
            }
        } else if (self->m_mode == Learn) {
            st.learn(run->value, self->m_ctx.settings->learnTolerance());
        } else {
            st.evaluate(run->value);
            if (st.status == StepStatus::Fail)
                self->log(LogModel::Warning,
                          QStringLiteral("FAIL %1: %2").arg(st.name, TestStepModel::formatValue(run->value, testKindUnit(st.kind))));
        }
        self->m_ctx.steps->updateStep(run->row, st);
        // Always lift the probes before reporting the step done.
        self->raiseAll([self, done](bool raised, const QString &e) {
            if (!raised && self)
                self->log(LogModel::Error, QStringLiteral("Could not raise probes: %1").arg(e));
            done();
        });
    });
}
