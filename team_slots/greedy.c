#include "team_algorithms.h"
#include "plan_validation.h"
#include <string.h>

// Greedy 수강 로드맵
// 1. 필수 과목(전공필수 + 졸업경로)을 배치 가능한 학기가 적은 순으로 배치
// 2. 남은 학점을 채울 때까지 (과목, 학기) 하나씩 추가
// 기준: 초과학점 적은 것 -> 시스템/연구 RGTO 순서로 계획 점수 비교

static long g_evaluations; // 탐색 규모: 계획 점수 계산 횟수
long greedy_last_evaluations(void) { return g_evaluations; }

static int offset_of(const DS_Plan *p, int c)
{
    for (size_t i = 0; i < p->count; i++)
        if (p->choices[i].course_index == c) return p->choices[i].semester_offset;
    return -1;
}

// offset 학기의 배정 학점, offset < 0 이면 전체
static int half_in(const DS_Dataset *d, const DS_Plan *p, int offset)
{
    int sum = 0;
    for (size_t i = 0; i < p->count; i++)
        if (offset < 0 || p->choices[i].semester_offset == offset)
            sum += d->courses[p->choices[i].course_index].credits_half;
    return sum;
}

// 개설 학기(H9)와 학기 학점 상한(H5)
static int fits(const DS_Dataset *d, const DS_Context *s, const LexData *m,
                const DS_Plan *p, int c, int o)
{
    int term = (s->profile.start_term - 1 + o) % 2 + 1;
    return (m->offering_mask[c] & (1u << (term - 1))) &&
           half_in(d, p, o) + d->courses[c].credits_half <= s->profile.max_credits_half;
}

static int add_choice(DS_Plan *p, int c, int o)
{
    if (p->count >= DS_MAX_PLAN) return 0;
    p->choices[p->count++] = (DS_PlanChoice){c, o};
    return 1;
}

static int score_with(const DS_Dataset *d, const DS_Context *s, const LexData *m,
                      const DS_Plan *p, int c, int o, LexScore *out)
{
    DS_Plan trial = *p;
    char err[128];
    g_evaluations++;
    return add_choice(&trial, c, o) && lex_score_plan(d, s, &trial, m, out, err, sizeof err);
}

// 비교 불가(2)는 더 좋지 않은 것으로 본다
static int better(const LexScore *a, const LexScore *b, const DS_Context *s)
{
    return lex_compare(a, b, s->profile.metric_priority) == 1;
}

// 1단계: 필수 과목 

static int needed(const DS_Dataset *d, const DS_Context *s, const char *code)
{
    int ix = ds_find_course(d, code);
    return ix >= 0 && !s->already_completed[ix] ? ix : -1;
}

// 필수 과목 c 를 o 학기에 둘 수 있는지 (종합설계1 -> 2 순서 포함, H4)
static int slot_ok(const DS_Dataset *d, const DS_Context *s, const LexData *m,
                   const DS_Plan *p, int c, int o, int cap1, int cap2)
{
    if (!fits(d, s, m, p, c, o)) return 0;
    if (c == cap2 && cap1 >= 0) return o > offset_of(p, cap1);
    if (c == cap1 && cap2 >= 0) {
        for (int k = o + 1; k < s->profile.semester_count; k++)
            if (fits(d, s, m, p, cap2, k)) return 1;
        return 0;
    }
    return 1;
}

static TeamStatus place_required(const DS_Dataset *d, const DS_Context *s, const LexData *m, DS_Plan *p)
{
    const char *core[] = {"CSC2001", "CSC2007", "CSC2008", "CSC2011"};
    int route_a = !strcmp(s->profile.pathway_option, "A");
    int cap1 = needed(d, s, "CSC4018");
    int cap2 = route_a ? needed(d, s, "CSC4019") : -1;
    int need[7], n = 0;

    for (int i = 0; i < 4; i++)
        if ((need[n] = needed(d, s, core[i])) >= 0) n++;
    if (cap1 >= 0) need[n++] = cap1;
    if (cap2 >= 0) need[n++] = cap2;
    if (!route_a && (need[n] = needed(d, s, "SPECIAL_RESEARCH")) >= 0) n++;

    for (int placed = 0; placed < n; placed++) {
        // 넣을 학기가 가장 적은 과목부터 (종합설계2는 1 다음)
        int pick = -1, pick_n = 1 << 30;
        for (int i = 0; i < n; i++) {
            int c = need[i], k = 0;
            if (offset_of(p, c) >= 0 || (c == cap2 && cap1 >= 0 && offset_of(p, cap1) < 0)) continue;
            for (int o = 0; o < s->profile.semester_count; o++) k += slot_ok(d, s, m, p, c, o, cap1, cap2);
            if (k < pick_n) { pick = c; pick_n = k; }
        }
        if (pick < 0 || pick_n == 0) return TEAM_NO_SOLUTION;

        // 그 과목의 학기는 계획 점수가 가장 좋은 곳
        int best_o = -1;
        LexScore best, cur;
        for (int o = 0; o < s->profile.semester_count; o++)
            if (slot_ok(d, s, m, p, pick, o, cap1, cap2) && score_with(d, s, m, p, pick, o, &cur) &&
                (best_o < 0 || better(&cur, &best, s))) { best = cur; best_o = o; }
        if (best_o < 0 || !add_choice(p, pick, best_o)) return TEAM_NO_SOLUTION;
    }
    return TEAM_OK;
}

// 2단계: 남은 학점 채우기

static int pick_best(const DS_Dataset *d, const DS_Context *s, const LexData *m,
                     const DS_Plan *p, int *out_c, int *out_o)
{
    int have = half_in(d, p, -1), goal = s->profile.remaining_major_half;
    int found = 0, best_excess = 0;
    LexScore best, cur;

    for (int c = 0; c < (int)d->course_count; c++) {
        // 후보: 교육과정 내, 미이수, 학점 확인, 개설 이력, 선택 모듈 또는 필수 (H6, H8)
        if (!s->in_curriculum[c] || s->already_completed[c] || offset_of(p, c) >= 0 ||
            d->courses[c].credits_half <= 0 || !m->offering_mask[c] || !plan_course_allowed(d, s, m, c))
            continue;
        int excess = have + d->courses[c].credits_half - goal;
        if (excess < 0) excess = 0;
        for (int o = 0; o < s->profile.semester_count; o++) {
            if (!fits(d, s, m, p, c, o) || !score_with(d, s, m, p, c, o, &cur)) continue;
            if (!found || excess < best_excess || (excess == best_excess && better(&cur, &best, s))) {
                found = 1; best = cur; best_excess = excess; *out_c = c; *out_o = o;
            }
        }
    }
    return found;
}

TeamStatus team_run_greedy(const DS_Dataset *d, const DS_Context *s, const LexData *m, DS_Plan *r)
{
    if (!d || !s || !m || !r) return TEAM_INTERNAL_ERROR;
    memset(r, 0, sizeof *r);
    g_evaluations = 0;

    TeamStatus st = place_required(d, s, m, r);
    if (st != TEAM_OK) return st;

    while (half_in(d, r, -1) < s->profile.remaining_major_half) {
        int c, o;
        if (!pick_best(d, s, m, r, &c, &o)) return TEAM_NO_SOLUTION;
        if (!add_choice(r, c, o)) return TEAM_INTERNAL_ERROR;
    }

    PlanHardCheck check;
    switch (plan_validate_hard(d, s, r, m, &check)) {
    case PLAN_PASS: return TEAM_OK;
    case PLAN_FAIL: return TEAM_NO_SOLUTION;
    default:        return TEAM_INPUT_INCOMPLETE;
    }
}
