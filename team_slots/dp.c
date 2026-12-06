#include "plan_validation.h"
#include "team_algorithms.h"
#include <math.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

/*
 * 학기별로 수강 과목을 선택하는 DP.
 *
 * 상태: (현재까지 처리한 학기, 신규 이수 과목 집합)
 * 같은 상태에서는 앞으로 선택할 수 있는 과목과 최종 점수의 분모가 같다.
 * 따라서 G의 준수 쌍 수, T의 거리 합, O의 점수 합을 비교해 한 계획을 남긴다.
 * 부분 계획의 평균 점수를 비교하면 최적해를 잘못 제거할 수 있다.
 *
 * 일반 권장 순서는 점수로만 평가하며, 같은 학기 수강은 순서 준수로 세지 않는다.
 * 자원 한도 초과는 '해 없음'과 구분하여 TEAM_RESOURCE_LIMIT로 반환한다.
 */
#define DP_MAX_COURSES 63
#ifndef DP_MAX_STATES
#define DP_MAX_STATES 524288u
#endif
#ifndef DP_MAX_TRANSITIONS
#define DP_MAX_TRANSITIONS 30000000u
#endif
#define DP_HASH_SIZE (DP_MAX_STATES * 2u)
_Static_assert(DP_MAX_STATES > 0 && (DP_MAX_STATES & (DP_MAX_STATES - 1)) == 0,
               "DP_MAX_STATES must be a power of two");
#ifndef DP_TRACE
#define DP_TRACE 1
#endif

typedef struct {
    uint64_t mask;
    int satisfied_pairs, timing_distance_sum;
    double offering_score_sum;
    unsigned char assigned_semester[DP_MAX_COURSES];
} State;

typedef struct {
    State *states;
    unsigned *slots;
    size_t count;
} Layer;

typedef struct {
    const DS_Dataset *dataset;
    const DS_Context *student;
    const LexData *metrics;
    int course_count, course_index[DP_MAX_COURSES], credits_half[DP_MAX_COURSES],
        recommended_term[DP_MAX_COURSES];
    double offering_score[DP_MAX_COURSES][2];
    uint64_t predecessor_mask[DP_MAX_COURSES], mandatory_mask, capstone1_mask, capstone2_mask;
    int credit_upper_half, semester_offset, has_error;
    size_t transitions, peak_states;
    Layer next;
    const State *previous;
} Solver;

/* 과목 집합에 포함된 과목 수를 센다. */
static int count_bits(uint64_t x) {
    int course_count = 0;
    while (x) {
        x &= x - 1;
        course_count++;
    }
    return course_count;
}

/* 같은 과목 집합을 해시 테이블에서 찾기 위한 해시값. */
static size_t hash_mask(uint64_t x) {
    x ^= x >> 30;
    x *= UINT64_C(0xbf58476d1ce4e5b9);
    x ^= x >> 27;
    x *= UINT64_C(0x94d049bb133111eb);
    x ^= x >> 31;
    return (size_t)x & (DP_HASH_SIZE - 1);
}

static int allocate_layer(Layer *layer) {
    layer->states = malloc(DP_MAX_STATES * sizeof *layer->states);
    layer->slots = calloc(DP_HASH_SIZE, sizeof *layer->slots);
    layer->count = 0;
    return layer->states && layer->slots;
}

static void free_layer(Layer *layer) {
    free(layer->states);
    free(layer->slots);
    memset(layer, 0, sizeof *layer);
}

/* 같은 학기·같은 과목 집합에 도달한 두 부분 계획을 비교한다. */
static int state_is_better(const Solver *solver, const State *first, const State *second) {
    for (int k = 0; k < 4; k++) {
        switch (solver->student->profile.metric_priority[k]) {
        case 'G':
            if (first->satisfied_pairs != second->satisfied_pairs) {
                return first->satisfied_pairs > second->satisfied_pairs;
            }
            break;
        case 'T':
            if (first->timing_distance_sum != second->timing_distance_sum) {
                return first->timing_distance_sum < second->timing_distance_sum;
            }
            break;
        case 'O':
            if (fabs(first->offering_score_sum - second->offering_score_sum) > 1e-12) {
                return first->offering_score_sum > second->offering_score_sum;
            }
            break;
        default:
            break; /* 선택 과목 집합이 같으므로 R은 동일하다. */
        }
    }
    return 0;
}

/* 이번 학기 선택을 반영하고, 다음 DP 층에 저장한다. */
static void save_transition(Solver *solver, uint64_t added_mask) {
    if (solver->has_error) {
        return;
    }
    if (++solver->transitions > DP_MAX_TRANSITIONS) {
        solver->has_error = 1;
        return;
    }
    if ((added_mask & solver->capstone2_mask) && solver->capstone1_mask &&
        !(solver->previous->mask & solver->capstone1_mask)) {
        return;
    }
    State candidate = *solver->previous;
    candidate.mask |= added_mask;
    for (int i = 0; i < solver->course_count; i++) {
        if (added_mask & (UINT64_C(1) << i)) {
            candidate.assigned_semester[i] = (unsigned char)solver->semester_offset;
            candidate.satisfied_pairs +=
                count_bits(solver->predecessor_mask[i] & solver->previous->mask);
            if (solver->recommended_term[i] >= 0) {
                candidate.timing_distance_sum +=
                    abs(2 * (solver->student->profile.current_grade - 1) +
                        solver->student->profile.start_term + solver->semester_offset -
                        solver->recommended_term[i]);
            }
            candidate.offering_score_sum +=
                solver->offering_score[i][(solver->student->profile.start_term - 1 +
                                           solver->semester_offset) %
                                          2];
        }
    }
    size_t hash_index = hash_mask(candidate.mask);
    while (solver->next.slots[hash_index]) {
        State *existing = &solver->next.states[solver->next.slots[hash_index] - 1];
        if (existing->mask == candidate.mask) {
            if (state_is_better(solver, &candidate, existing)) {
                *existing = candidate;
            }
            return;
        }
        hash_index = (hash_index + 1) & (DP_HASH_SIZE - 1);
    }
    if (solver->next.count == DP_MAX_STATES) {
        solver->has_error = 1;
        return;
    }
    solver->next.states[solver->next.count] = candidate;
    solver->next.slots[hash_index] = (unsigned)++solver->next.count;
}

/* 각 과목을 이번 학기에 수강할지 건너뛸지 나누어 탐색한다. */
static void enumerate_semester_choices(Solver *solver, int position, uint64_t added_mask,
                                       int semester_credits_half, int committed_credits_half) {
    if (solver->has_error) {
        return;
    }
    if (position == solver->course_count) {
        save_transition(solver, added_mask);
        return;
    }
    uint64_t bit = UINT64_C(1) << position;
    if (solver->previous->mask & bit) {
        enumerate_semester_choices(solver, position + 1, added_mask, semester_credits_half,
                                   committed_credits_half);
        return;
    }
    int available =
        solver->metrics->offering_mask[solver->course_index[position]] &
        (1u << ((solver->student->profile.start_term - 1 + solver->semester_offset) % 2));
    /* 필수과목을 마지막 개설 학기보다 늦게 배정할 수는 없다. */
    int opens_later = 0;
    for (int semester_offset = solver->semester_offset + 1;
         semester_offset < solver->student->profile.semester_count; semester_offset++) {
        if (solver->metrics->offering_mask[solver->course_index[position]] &
            (1u << ((solver->student->profile.start_term - 1 + semester_offset) % 2))) {
            opens_later = 1;
            break;
        }
    }
    if (!(solver->mandatory_mask & bit) || opens_later) {
        enumerate_semester_choices(solver, position + 1, added_mask, semester_credits_half,
                                   committed_credits_half);
    }
    /* 미이수 필수 학점은 이미 확보했다. 선택과목만 추가 예산을 사용한다. */
    int additional_credits = (solver->mandatory_mask & bit) ? 0 : solver->credits_half[position];
    if (available &&
        semester_credits_half + solver->credits_half[position] <=
            solver->student->profile.max_credits_half &&
        committed_credits_half + additional_credits <= solver->credit_upper_half) {
        enumerate_semester_choices(solver, position + 1, added_mask | bit,
                                   semester_credits_half + solver->credits_half[position],
                                   committed_credits_half + additional_credits);
    }
}

/* 주어진 학점 예산 안에서 정확한 학기별 DP를 수행한다. */
static TeamStatus search_with_credit_limit(Solver *solver, DS_Plan *result) {
    const DS_Dataset *dataset = solver->dataset;
    const DS_Context *student = solver->student;
    const LexData *metrics = solver->metrics;
    /* 2. 공집합에서 시작하여 한 학기씩 DP 상태를 확장한다. */
    Layer current = {0};
    TeamStatus status = TEAM_NO_SOLUTION;
    if (!allocate_layer(&current)) {
        free_layer(&current);
        return TEAM_INTERNAL_ERROR;
    }
    current.states[0] = (State){0};
    current.count = 1;
    for (solver->semester_offset = 0; solver->semester_offset < student->profile.semester_count;
         solver->semester_offset++) {
        if (!allocate_layer(&solver->next)) {
            status = TEAM_INTERNAL_ERROR;
            goto done;
        }
        for (size_t j = 0; j < current.count && !solver->has_error; j++) {
            solver->previous = &current.states[j];
            /* 선택한 전체 과목과 아직 선택하지 않은 필수과목의 학점을 확보한다. */
            int committed_credits_half = 0;
            for (int i = 0; i < solver->course_count; i++) {
                if ((solver->previous->mask | solver->mandatory_mask) & (UINT64_C(1) << i)) {
                    committed_credits_half += solver->credits_half[i];
                }
            }
            enumerate_semester_choices(solver, 0, 0, 0, committed_credits_half);
        }
        free_layer(&current);
        current = solver->next;
        memset(&solver->next, 0, sizeof solver->next);
        if (current.count > solver->peak_states) {
            solver->peak_states = current.count;
        }
        if (solver->has_error) {
            status = TEAM_RESOURCE_LIMIT;
            goto done;
        }
        if (!current.count) {
            goto done;
        }
    }
    /* 3. 완성된 계획은 공통 검증·평가 함수로 비교한다. */
    PlanHardCheck best_hard_check = {0};
    LexScore best_score = {0};
    for (size_t j = 0; j < current.count; j++) {
        State *candidate = &current.states[j];
        if ((candidate->mask & solver->mandatory_mask) != solver->mandatory_mask) {
            continue;
        }
        DS_Plan plan = {0};
        for (int i = 0; i < solver->course_count; i++) {
            if (candidate->mask & (UINT64_C(1) << i)) {
                plan.choices[plan.count++] =
                    (DS_PlanChoice){solver->course_index[i], candidate->assigned_semester[i]};
            }
        }
        PlanHardCheck hard;
        if (plan_validate_hard(dataset, student, &plan, metrics, &hard) != PLAN_PASS) {
            continue;
        }
        LexScore score;
        char error_message[256];
        if (!lex_score_plan(dataset, student, &plan, metrics, &score, error_message,
                            sizeof error_message)) {
            status = TEAM_INTERNAL_ERROR;
            goto done;
        }
        int comparison = status == TEAM_OK
                             ? plan_compare_valid(&hard, &score, &best_hard_check, &best_score,
                                                  student->profile.metric_priority)
                             : 1;
        if (comparison == 2) {
            status = TEAM_INPUT_INCOMPLETE;
            goto done;
        }
        if (comparison == 1) {
            *result = plan;
            best_hard_check = hard;
            best_score = score;
            status = TEAM_OK;
        }
    }
/* 성공 여부와 관계없이 할당한 DP 메모리를 해제한다. */
done:
#if DP_TRACE
    fprintf(stderr,
            "DP 탐색: 전이 수=%zu, 최대 보관 상태 수=%zu, 상태·해시 배열 최대 예약량=%zu바이트%s\n",
            solver->transitions, solver->peak_states,
            2 * DP_MAX_STATES * sizeof(State) + 2 * DP_HASH_SIZE * sizeof(unsigned),
            solver->has_error ? " [탐색 한도 초과: 최적해 확인 미완료]" : "");
#endif
    if (status != TEAM_OK) {
        result->count = 0;
    }
    free_layer(&current);
    free_layer(&solver->next);
    return status;
}

/* 진입점: 입력 확인 → 후보 구성 → 학기별 DP → 최종 계획 비교. */
TeamStatus team_run_dp(const DS_Dataset *dataset, const DS_Context *student, const LexData *metrics,
                       DS_Plan *result) {
    if (!result) {
        return TEAM_INPUT_INCOMPLETE;
    }
    result->count = 0;
    if (!dataset || !student || !metrics || !dataset->courses ||
        (metrics->rec_count && !metrics->recs) ||
        (metrics->external_edge_count && !metrics->external_edges) ||
        student->completed_count > DS_MAX_COMPLETED || !student->in_curriculum ||
        !student->already_completed || !metrics->offering_mask || !metrics->reach ||
        !metrics->sections || !metrics->module_by_year_course ||
        metrics->course_count != dataset->course_count || student->policy_index < 0 ||
        (size_t)student->policy_index >= dataset->policy_count ||
        student->profile.entry_year < 2025 || student->profile.entry_year > 2026 ||
        student->profile.semester_count < 1 || student->profile.semester_count > 16 ||
        student->profile.start_term < 1 || student->profile.start_term > 2 ||
        student->profile.current_grade < 1 || student->profile.current_grade > 12 ||
        student->profile.max_credits_half < 1 || student->profile.max_credits_half > 36 ||
        student->profile.remaining_major_half < 0 || student->profile.module_priority_count < 1 ||
        student->profile.module_priority_count > 16 ||
        !memchr(student->profile.metric_priority, '\0', sizeof student->profile.metric_priority) ||
        !lex_metric_priority_valid(student->profile.metric_priority) ||
        !memchr(student->profile.program, '\0', sizeof student->profile.program) ||
        strcmp(student->profile.program, "general") ||
        !memchr(student->profile.pathway_option, '\0', sizeof student->profile.pathway_option) ||
        (strcmp(student->profile.pathway_option, "A") &&
         strcmp(student->profile.pathway_option, "B"))) {
        return TEAM_INPUT_INCOMPLETE;
    }
    /* CSV를 거치지 않고 함수를 직접 호출해도 분야 번호·중복을 검사한다. */
    unsigned selected_modules = 0;
    for (int i = 0; i < student->profile.module_priority_count; i++) {
        int module = student->profile.module_priority[i];
        if (module < 1 || module > DS_MODULE_COUNT || (selected_modules & (1u << module))) {
            return TEAM_INPUT_INCOMPLETE;
        }
        selected_modules |= 1u << module;
    }
    /* 1. 학생이 선택한 모듈과 미이수 필수과목으로 후보를 구성한다. */
    Solver solver = {0};
    solver.dataset = dataset;
    solver.student = student;
    solver.metrics = metrics;
    const char *required_course_ids[] = {
        "CSC2001", "CSC2007",
        "CSC2008", "CSC2011",
        "CSC4018", !strcmp(student->profile.pathway_option, "A") ? "CSC4019" : "SPECIAL_RESEARCH"};
    for (int j = 0; j < 6; j++) {
        if (ds_find_course(dataset, required_course_ids[j]) < 0) {
            return TEAM_INPUT_INCOMPLETE;
        }
    }
    int mandatory_credits_half = 0, max_course_credits_half = 0, available_credits_half = 0;
    for (size_t i = 0; i < dataset->course_count; i++) {
        if (student->in_curriculum[i] && !student->already_completed[i] &&
            plan_course_allowed(dataset, student, metrics, (int)i)) {
            if (solver.course_count == DP_MAX_COURSES) {
                return TEAM_RESOURCE_LIMIT;
            }
            int k = solver.course_count++;
            solver.course_index[k] = (int)i;
            solver.credits_half[k] = dataset->courses[i].credits_half;
            if (solver.credits_half[k] <= 0) {
                return TEAM_INPUT_INCOMPLETE;
            }
            available_credits_half += solver.credits_half[k];
            if (solver.credits_half[k] > max_course_credits_half) {
                max_course_credits_half = solver.credits_half[k];
            }
            for (int j = 0; j < 6; j++) {
                if (!strcmp(dataset->courses[i].id, required_course_ids[j])) {
                    solver.mandatory_mask |= UINT64_C(1) << k;
                    mandatory_credits_half += solver.credits_half[k];
                }
            }
            if (!strcmp(dataset->courses[i].id, "CSC4018")) {
                solver.capstone1_mask = UINT64_C(1) << k;
            }
            if (!strcmp(dataset->courses[i].id, "CSC4019")) {
                solver.capstone2_mask = UINT64_C(1) << k;
            }
            solver.recommended_term[k] = -1;
            if (strcmp(dataset->courses[i].id, "SPECIAL_RESEARCH")) {
                for (size_t j = 0; j < metrics->rec_count; j++) {
                    if (metrics->recs[j].policy == student->policy_index &&
                        metrics->recs[j].course == (int)i) {
                        solver.recommended_term[k] =
                            2 * (metrics->recs[j].target_grade - 1) + metrics->recs[j].target_term;
                        break;
                    }
                }
                int first = metrics->sections[4 * i] + metrics->sections[4 * i + 2],
                    second = metrics->sections[4 * i + 1] + metrics->sections[4 * i + 3],
                    max_sections = first > second ? first : second;
                if (solver.recommended_term[k] < 0 || max_sections <= 0) {
                    return TEAM_INPUT_INCOMPLETE;
                }
                solver.offering_score[k][0] = (double)first / max_sections;
                solver.offering_score[k][1] = (double)second / max_sections;
            }
        }
    }
    for (int j = 0; j < 6; j++) {
        int course_index = ds_find_course(dataset, required_course_ids[j]);
        if (!student->already_completed[course_index] &&
            (!student->in_curriculum[course_index] || !metrics->offering_mask[course_index])) {
            return TEAM_NO_SOLUTION;
        }
    }
    if (solver.capstone1_mask && !strcmp(student->profile.pathway_option, "A") &&
        student->already_completed[ds_find_course(dataset, "CSC4019")]) {
        return TEAM_NO_SOLUTION;
    }
    if (student->profile.remaining_major_half > available_credits_half ||
        student->profile.remaining_major_half >
            student->profile.semester_count * student->profile.max_credits_half) {
        return TEAM_NO_SOLUTION;
    }
    solver.credit_upper_half = student->profile.remaining_major_half + max_course_credits_half - 1;
    if (solver.credit_upper_half < mandatory_credits_half) {
        solver.credit_upper_half = mandatory_credits_half;
    }
    for (int i = 0; i < solver.course_count; i++) {
        for (int j = 0; j < solver.course_count; j++) {
            if (metrics
                    ->reach[((size_t)(student->profile.entry_year - 2025) * dataset->course_count +
                             (size_t)solver.course_index[j]) *
                                dataset->course_count +
                            (size_t)solver.course_index[i]]) {
                solver.predecessor_mask[i] |= UINT64_C(1) << j;
            }
        }
    }
    /* 초과학점이 최우선이므로 가능한 총 학점 예산을 작은 순서로 검사한다.
     * 먼저 0/1 학점 DP로 필수과목+선택과목으로 만들 수 있는 예산만 남긴다.
     * 작은 예산이 시간표 제약으로 불가능하면 다음 예산으로 진행한다.
     */
    int capacity_half = student->profile.semester_count * student->profile.max_credits_half;
    if (mandatory_credits_half > capacity_half) {
        return TEAM_NO_SOLUTION;
    }
    int max_budget_half = solver.credit_upper_half;
    if (max_budget_half > capacity_half) {
        max_budget_half = capacity_half;
    }
    unsigned char reachable[16 * 36 + 1] = {0};
    reachable[mandatory_credits_half] = 1;
    for (int i = 0; i < solver.course_count; i++) {
        if (solver.mandatory_mask & (UINT64_C(1) << i)) {
            continue;
        }
        for (int budget = max_budget_half; budget >= solver.credits_half[i]; budget--) {
            if (reachable[budget - solver.credits_half[i]]) {
                reachable[budget] = 1;
            }
        }
    }
    for (int budget = student->profile.remaining_major_half; budget <= max_budget_half; budget++) {
        if (!reachable[budget]) {
            continue;
        }
        solver.credit_upper_half = budget;
        TeamStatus status = search_with_credit_limit(&solver, result);
        if (status != TEAM_NO_SOLUTION) {
            return status;
        }
    }
    return TEAM_NO_SOLUTION;
}
