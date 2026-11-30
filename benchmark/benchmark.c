/*
 * Copyright (c) 2007 - 2026 Joseph Gaeddert
 *
 * Permission is hereby granted, free of charge, to any person obtaining a copy
 * of this software and associated documentation files (the "Software"), to deal
 * in the Software without restriction, including without limitation the rights
 * to use, copy, modify, merge, publish, distribute, sublicense, and/or sell
 * copies of the Software, and to permit persons to whom the Software is
 * furnished to do so, subject to the following conditions:
 *
 * The above copyright notice and this permission notice shall be included in
 * all copies or substantial portions of the Software.
 *
 * THE SOFTWARE IS PROVIDED "AS IS", WITHOUT WARRANTY OF ANY KIND, EXPRESS OR
 * IMPLIED, INCLUDING BUT NOT LIMITED TO THE WARRANTIES OF MERCHANTABILITY,
 * FITNESS FOR A PARTICULAR PURPOSE AND NONINFRINGEMENT. IN NO EVENT SHALL THE
 * AUTHORS OR COPYRIGHT HOLDERS BE LIABLE FOR ANY CLAIM, DAMAGES OR OTHER
 * LIABILITY, WHETHER IN AN ACTION OF CONTRACT, TORT OR OTHERWISE, ARISING FROM,
 * OUT OF OR IN CONNECTION WITH THE SOFTWARE OR THE USE OR OTHER DEALINGS IN
 * THE SOFTWARE.
 */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "liquid.h"
#include "liquid.benchmark.h"

// print benchmark info
int liquid_benchmark_print_info(liquid_benchmark _q, unsigned int _index)
{
    liquid_log_info("index=%4u, name=%s, description=%s, keywords=%s",
        _index, _q->name, _q->docstr, _q->keywords);
    return LIQUID_OK;
}

// print benchmark status
int liquid_benchmark_print_status(liquid_benchmark _q)
{
    if (_q->status == LIQUID_BENCHMARK_SKIP)
        return LIQUID_OK;

    if (_q->status == LIQUID_BENCHMARK_NOTRUN) {
        liquid_log_warn("%-30s: could not run", _q->name);
        return LIQUID_OK;
    }

    float trials_format = (float)(_q->num_trials);  char tu = liquid_convert_units(&trials_format);
    float extime_format = _q->runtime_execute;      char eu = liquid_convert_units(&extime_format);
    float rate_format   = _q->rate;                 char ru = liquid_convert_units(&rate_format);

    liquid_log_info("%-30s: %6.2f %c trials / %6.2f %cs (%6.2f %c t/s)",
        _q->name,
        trials_format, tu,
        extime_format, eu,
        rate_format, ru);
    return LIQUID_OK;
}

// execute benchmark: repeatedly run with growing iteration count until execution time
// meets the target time, then compute throughput and processor efficiency
int liquid_benchmark_execute(liquid_benchmark  _q,
                             unsigned long int _num_trials,
                             float             _target_runtime)
{
    _q->status = LIQUID_BENCHMARK_ACTIVE;

    // create a timer to track the total time spent running this benchmark
    liquid_timer timer_total = liquid_timer_create(LIQUID_TIMER_RUSAGE);

    unsigned int num_attempts = 0;
    float runtime_trial   = 0.0f;   // runtime of the trial including startup time
    float runtime_execute = 0.0f;   // runtime of just the execution method
    for (num_attempts=1; num_attempts<30; num_attempts++)
    {
        // create a timer to measure runtime of the trial
        liquid_timer timer_trial = liquid_timer_create(LIQUID_TIMER_RUSAGE);

        // measure execution time
        runtime_execute = _q->func(_num_trials);

        // measure the trial runtime
        runtime_trial = liquid_toc(timer_trial);

        liquid_log_debug("%s : runtime trial=%.6f s, runtime execute=%.6f, overhead=%6.2f %%, trials=%lu",
            _q->name, runtime_trial, runtime_execute, 100.*(runtime_trial-runtime_execute)/runtime_trial, _num_trials);

        // negative runtime signals the benchmark cannot run (e.g. missing
        // dependency); mark as not-run
        if (runtime_execute < 0.0f) {
            _q->status = LIQUID_BENCHMARK_NOTRUN;
            //liquid_log_warn("benchmark '%s' could not run", _q->name);
            return LIQUID_OK;
        }

        if (runtime_execute > _target_runtime)
            break;

        // adjust iteration count and retry
        if (runtime_execute <= 0) // not enough trials to register any time
            _num_trials *= 32;
        else if (_target_runtime / runtime_execute > 256) // sufficiently far away; take a large step
            _num_trials *= 256;
        else // reasonably close to interpolate target number of trials
            _num_trials *= 1.2 * _target_runtime / runtime_execute;
    }
    if (num_attempts >= 30) {
        _q->status = LIQUID_BENCHMARK_DONE;
        return liquid_error(LIQUID_ENOCONV, "benchmark '%s' could not reach target time after %u attempts",
            _q->name, num_attempts);
    }

    _q->runtime_total    = liquid_toc(timer_total);
    _q->runtime_trial    = runtime_trial;
    _q->runtime_execute  = runtime_execute;
    _q->num_trials       = _num_trials;
    _q->rate             = (float)(_q->num_trials) / _q->runtime_execute;
    _q->cycles_per_trial = 0; // TODO: bench_cpu_clock / _q->rate;
    _q->status           = LIQUID_BENCHMARK_DONE;
    return LIQUID_OK;
}

// create registry from a NULL-terminated list of benchmarks
liquid_benchmark_registry liquid_benchmark_registry_create(liquid_benchmark * _benchmarks)
{
    unsigned int max_benchmarks = 8000;  // safeguard
    unsigned int num_benchmarks = 0;
    while (_benchmarks[num_benchmarks] != NULL && num_benchmarks < max_benchmarks)
        num_benchmarks++;
    if (num_benchmarks >= max_benchmarks) {
        fprintf(stderr, "error: number of benchmarks exceeds maximum (%u)\n", max_benchmarks);
        return NULL;
    }

    liquid_benchmark_registry q = (liquid_benchmark_registry)malloc(sizeof(struct liquid_benchmark_registry_s));
    q->num_benchmarks = num_benchmarks;
    q->benchmarks     = _benchmarks;
    q->timer          = liquid_timer_create(LIQUID_TIMER_CLOCK);

    // schedule all benchmarks to run by default
    liquid_benchmark_registry_schedule_all(q);
    return q;
}

// destroy registry
int liquid_benchmark_registry_destroy(liquid_benchmark_registry _q)
{
    liquid_timer_destroy(_q->timer);
    free(_q);
    return LIQUID_OK;
}

// schedule all benchmarks to run
int liquid_benchmark_registry_schedule_all(liquid_benchmark_registry _q)
{
    unsigned int i;
    for (i=0; i<_q->num_benchmarks; i++)
        _q->benchmarks[i]->status = LIQUID_BENCHMARK_SCHED;
    return LIQUID_OK;
}

// schedule one specific benchmark to run (skip the rest)
int liquid_benchmark_registry_schedule_one(liquid_benchmark_registry _q, unsigned int _id)
{
    unsigned int i;
    for (i=0; i<_q->num_benchmarks; i++)
        _q->benchmarks[i]->status = (i == _id) ? LIQUID_BENCHMARK_SCHED : LIQUID_BENCHMARK_SKIP;
    if (_id >= _q->num_benchmarks)
        fprintf(stderr, "error: id (%u) exceeds number of benchmarks (%u)\n", _id, _q->num_benchmarks);
    return LIQUID_OK;
}

// schedule only benchmarks whose name matches the search string
int liquid_benchmark_registry_schedule_search(liquid_benchmark_registry _q, const char * _query)
{
    unsigned int i;
    unsigned int num_found = 0;
    for (i=0; i<_q->num_benchmarks; i++) {
        if (strstr(_q->benchmarks[i]->name, _query) != NULL) {
            _q->benchmarks[i]->status = LIQUID_BENCHMARK_SCHED;
            num_found++;
        } else {
            _q->benchmarks[i]->status = LIQUID_BENCHMARK_SKIP;
        }
    }
    if (num_found == 0)
        printf("no benchmarks matched query '%s'\n", _query);
    return LIQUID_OK;
}

// filter benchmarks based on keywords; only benchmarks matching all requested
// keywords will be marked to run
//  _q          : benchmark registry
//  _keywords   : string with comma-separated values, e.g. "fft,composite"
int liquid_benchmark_registry_schedule_keywords(liquid_benchmark_registry _q,
                                                const char * _keywords)
{
    if (_keywords == NULL || strlen(_keywords)==0)
        return LIQUID_OK;

    // only schedule benchmarks whose keywords contain *all* requested keywords
    unsigned int num_found = 0;
    unsigned int i;
    for (i = 0; i < _q->num_benchmarks; i++) {
        liquid_benchmark b = _q->benchmarks[i];
        int              match = liquid_keywords_subset(b->keywords, _keywords);
        b->status = match ? LIQUID_BENCHMARK_SCHED : LIQUID_BENCHMARK_SKIP;
        if (match) num_found++;
    }

    if (num_found == 0)
        printf("no benchmarks matched keywords '%s'\n", _keywords);

    return LIQUID_OK;
}

// find specific benchmark that matches name
liquid_benchmark liquid_benchmark_registry_find(liquid_benchmark_registry _q,
                                                const char * _name)
{
    unsigned int i;
    for (i=0; i<_q->num_benchmarks; i++)
    {
        if (strcmp(_q->benchmarks[i]->name, _name) == 0)
            return _q->benchmarks[i];
    }
    return liquid_error_config("could not find benchmark with name '%s'",_name);
}

// run all scheduled benchmarks
int liquid_benchmark_registry_execute(liquid_benchmark_registry _q)
{
    unsigned int i;
    for (i=0; i<_q->num_benchmarks; i++) {
        liquid_benchmark b = _q->benchmarks[i];
        if (b->status == LIQUID_BENCHMARK_SCHED)
            liquid_benchmark_execute(b, 1LU, 0.1f);
    }
    return LIQUID_OK;
}

// print status of all benchmarks
int liquid_benchmark_registry_print_status(liquid_benchmark_registry _q)
{
    liquid_log_info("=========== benchmark results ===========");
    unsigned int i;
    for (i=0; i<_q->num_benchmarks; i++)
        liquid_benchmark_print_status(_q->benchmarks[i]);
    return LIQUID_OK;
}

// print summary of benchmark run
int liquid_benchmark_registry_print_summary(liquid_benchmark_registry _q)
{
    // accumulate per-benchmark extime into total benchmark time, and count
    // how many benchmarks actually ran (vs skipped/not-run)
    float        runtime_total   = 0.0f;
    float        runtime_execute = 0.0f;
    unsigned int num_run = 0;
    unsigned int num_notrun = 0;
    unsigned int i;
    for (i=0; i<_q->num_benchmarks; i++) {
        if (_q->benchmarks[i]->status == LIQUID_BENCHMARK_DONE) {
            runtime_total   += _q->benchmarks[i]->runtime_total;
            runtime_execute += _q->benchmarks[i]->runtime_execute;
            num_run++;
        } else if (_q->benchmarks[i]->status == LIQUID_BENCHMARK_NOTRUN) {
            num_notrun++;
        }
    }

    // efficiency: fraction of wall-clock time spent running benchmarks
    float efficiency = (runtime_total > 0.0f) ? runtime_execute / runtime_total : 0.0f;

    liquid_log_info("=========== benchmark summary ===========");
    liquid_log_info("benchmarks: %u / %u / %u (run / not-run / total)",
        num_run, num_notrun, _q->num_benchmarks);
    liquid_log_info("runtime execute: %.3f s", runtime_execute);
    liquid_log_info("runtime total  : %.3f s", runtime_total);
    liquid_log_info("efficiency     : %.1f%%", efficiency * 100.0f);
    return LIQUID_OK;
}

// check benchmarks for invalid configurations
int liquid_benchmark_registry_audit(liquid_benchmark_registry _q)
{
    // iterate over all benchmarks
    unsigned int i;
    unsigned int num_benchmarks = 0;
    unsigned int num_warnings   = 0;
    for (i=0; i<_q->num_benchmarks; i++)
    {
        liquid_benchmark benchmark = _q->benchmarks[i];

        // only consider benchmarks that were run
        if (benchmark->status != LIQUID_BENCHMARK_DONE)
            continue;

        num_benchmarks++;

        // benchmark was run; ensure there was at least one trial
        if (benchmark->num_trials==0)
        {
            liquid_log_warn("no trials run in %s", benchmark->name);
            num_warnings++;
        }

        // check document string
        if (!strlen(benchmark->docstr))
        {
            liquid_log_warn("missing document string in %s", benchmark->name);
            num_warnings++;
        }

        // check document string
        if (strcmp(benchmark->docstr,"description")==0)
        {
            liquid_log_warn("missing description in %s", benchmark->name);
            num_warnings++;
        }

        // check keywords
        if (!strlen(benchmark->keywords))
        {
            liquid_log_warn("missing keywords in %s", benchmark->name);
            num_warnings++;
        }
    }
    liquid_log_info("audit yielded %u warnings across %u benchmarks", num_warnings, num_benchmarks);

    return LIQUID_OK;
}

// export registry results to JSON
int liquid_benchmark_registry_json(liquid_benchmark_registry _q, FILE * _fid)
{
    fprintf(_fid, "  \"benchmarks\" : [\n");
    unsigned int i;
    for (i=0; i<_q->num_benchmarks; i++) {
        liquid_benchmark b = _q->benchmarks[i];
        fprintf(_fid,
            "    {\"id\":%4u, \"trials\":%12lu, \"extime\":%12.4e, \"rate\":%12.4e, \"cycles_per_trial\":%12.4e, \"name\":\"%s\"}%s\n",
            i,
            b->num_trials,
            b->runtime_execute,
            b->rate,
            b->cycles_per_trial,
            b->name,
            (i == _q->num_benchmarks-1) ? "" : ",");
    }
    fprintf(_fid, "  ]\n");
    return LIQUID_OK;
}

