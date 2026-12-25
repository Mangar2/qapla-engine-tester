/**
 * @license
 * This program is free software: you can redistribute it and/or modify
 * it under the terms of the GNU General Public License as published by
 * the Free Software Foundation, either version 3 of the License, or
 * (at your option) any later version.

 * This program is distributed in the hope that it will be useful,
 * but WITHOUT ANY WARRANTY; without even the implied warranty of
 * MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
 * GNU General Public License for more details.

 * You should have received a copy of the GNU General Public License
 * along with this program.  If not, see <http://www.gnu.org/licenses/>.
 *
 * @author Volker Böhm
 * @copyright Copyright (c) 2026 Volker Böhm
 */

#include "clop-model.h"

#include <algorithm>
#include <cmath>
#include <limits>
#include <numeric>
#include <random>

namespace QaplaTester {

namespace {

[[nodiscard]] double sigmoid(double value) {
    if (value >= 0.0) {
        const double expValue = std::exp(-value);
        return 1.0 / (1.0 + expValue);
    }

    const double expValue = std::exp(value);
    return expValue / (1.0 + expValue);
}

[[nodiscard]] double clampExpInput(double value) {
    return std::clamp(value, -40.0, 40.0);
}

[[nodiscard]] double clampProbability(double value) {
    return std::clamp(value, 1e-9, 1.0 - 1e-9);
}

[[nodiscard]] std::vector<double> solveByGaussElimination(
	std::vector<double>& matrix,
	const std::vector<double>& rhs,
	size_t dimension) {

	auto step = rhs;
	for (size_t col = 0; col < dimension; ++col) {
		const double pivot = matrix[col * dimension + col];
		if (std::abs(pivot) < 1e-15) {
			continue;
		}
		for (size_t row = col + 1; row < dimension; ++row) {
			const double factor = matrix[row * dimension + col] / pivot;
			for (size_t inner = col + 1; inner < dimension; ++inner) {
				matrix[row * dimension + inner] -= factor * matrix[col * dimension + inner];
			}
			step[row] -= factor * step[col];
		}
	}
	for (size_t col = dimension; col > 0; --col) {
		const size_t idx = col - 1;
		for (size_t inner = col; inner < dimension; ++inner) {
			step[idx] -= matrix[idx * dimension + inner] * step[inner];
		}
		const double pivot = matrix[idx * dimension + idx];
		if (std::abs(pivot) > 1e-15) {
			step[idx] /= pivot;
		}
	}
	return step;
}

/**
 * @brief Cholesky factor (lower triangle) of a symmetric matrix.
 * @return Empty if the matrix is not safely positive definite.
 */
[[nodiscard]] std::vector<double> choleskyFactor(const std::vector<double>& matrix, size_t dimension) {
    constexpr double relativeTolerance = 1e-10;
    std::vector<double> factor(dimension * dimension, 0.0);
    for (size_t row = 0; row < dimension; ++row) {
        for (size_t col = 0; col <= row; ++col) {
            double sum = matrix[row * dimension + col];
            for (size_t inner = 0; inner < col; ++inner) {
                sum -= factor[row * dimension + inner] * factor[col * dimension + inner];
            }
            if (row != col) {
                factor[row * dimension + col] = sum / factor[col * dimension + col];
                continue;
            }
            if (!(sum > relativeTolerance * matrix[row * dimension + row])) {
                return {};
            }
            factor[row * dimension + row] = std::sqrt(sum);
        }
    }
    return factor;
}

/**
 * @brief Solves factor * x = values in place.
 */
void solveLower(const std::vector<double>& factor, std::vector<double>& values) {
    const size_t dimension = values.size();
    for (size_t row = 0; row < dimension; ++row) {
        for (size_t col = 0; col < row; ++col) {
            values[row] -= factor[row * dimension + col] * values[col];
        }
        values[row] /= factor[row * dimension + row];
    }
}

/**
 * @brief Solves transposed(factor) * x = values in place.
 */
void solveUpper(const std::vector<double>& factor, std::vector<double>& values) {
    const size_t dimension = values.size();
    for (size_t row = dimension; row-- > 0;) {
        for (size_t col = row + 1; col < dimension; ++col) {
            values[row] -= factor[col * dimension + row] * values[col];
        }
        values[row] /= factor[row * dimension + row];
    }
}

/**
 * @brief Converts a chi-square value to the matching standard normal value (Wilson-Hilferty).
 */
[[nodiscard]] double chiSquareToNormal(double chiSquare, size_t degreesOfFreedom) {
    const auto degrees = static_cast<double>(degreesOfFreedom);
    const double variance = 2.0 / (9.0 * degrees);
    return (std::cbrt(chiSquare / degrees) - 1.0 + variance) / std::sqrt(variance);
}

[[nodiscard]] std::vector<size_t> buildFoldIds(size_t recentCount, uint32_t folds, std::mt19937& rng) {
    std::vector<size_t> sampleIndex(recentCount, 0);
    std::iota(sampleIndex.begin(), sampleIndex.end(), 0);
    std::shuffle(sampleIndex.begin(), sampleIndex.end(), rng);

    std::vector<size_t> foldIds(recentCount, 0);
    for (size_t index = 0; index < recentCount; ++index) {
        foldIds[sampleIndex[index]] = index % static_cast<size_t>(folds);
    }
    return foldIds;
}

[[nodiscard]] std::vector<double> extractRecentOutcomes(
    const std::vector<CLOPModelSample>& samples,
    size_t offset,
    size_t recentCount) {

    std::vector<double> outcomes(recentCount, 0.0);
    for (size_t localIndex = 0; localIndex < recentCount; ++localIndex) {
        outcomes[localIndex] = samples[offset + localIndex].outcome;
    }
    return outcomes;
}

} // namespace

CLOPModel::CLOPModel(const CLOPConfig& config)
    : config_(config) {
}

std::vector<double> CLOPModel::denormalizeValues(const std::vector<double>& normalizedValues) const {
    std::vector<double> values;
    values.reserve(normalizedValues.size());
    for (size_t index = 0; index < normalizedValues.size(); ++index) {
        const auto& parameter = config_.parameters[index];
        const double span = parameter.maxValue - parameter.minValue;
        const double mapped = (normalizedValues[index] + 1.0) * 0.5;
        values.push_back(parameter.minValue + std::clamp(mapped, 0.0, 1.0) * span);
    }
    return values;
}

std::vector<double> CLOPModel::normalizeValues(const std::vector<double>& values) const {
    std::vector<double> normalized;
    normalized.reserve(values.size());
    for (size_t index = 0; index < values.size(); ++index) {
        const auto& parameter = config_.parameters[index];
        const double span = parameter.maxValue - parameter.minValue;
        if (std::abs(span) <= std::numeric_limits<double>::epsilon()) {
            normalized.push_back(0.0);
            continue;
        }
        const double mapped = (values[index] - parameter.minValue) / span;
        normalized.push_back(std::clamp(mapped * 2.0 - 1.0, -1.0, 1.0));
    }
    return normalized;
}

CLOPWeightDensity CLOPModel::updateDesignWeights(std::vector<CLOPModelSample>& samples) const {
    CLOPWeightDensity density;

    if (samples.empty()) {
        return density;
    }

    double previousSum = 0.0;
    for (auto& sample : samples) {
        sample.designWeight = 1.0;
        previousSum += 1.0;
    }

    for (uint32_t iteration = 0; iteration < config_.maxWeightIterations; ++iteration) {
        auto model = fitQuadraticLogisticRegression(samples);
        const double meanLogit = fitLogisticMean(samples);
        const double sigma = std::max(confidenceDeviation(meanLogit, samples), 1e-8);

        density.coefficients = model.coefficients;
        density.meanLogit = meanLogit;
        density.sigma = sigma;

        double nextSum = 0.0;
        for (auto& sample : samples) {
            const double quadraticValue = evaluateQuadratic(model, sample.normalizedValues);
            const double exponent = clampExpInput((quadraticValue - meanLogit) / (config_.h * sigma));
            const double newWeight = std::exp(exponent);
            sample.designWeight = std::min(sample.designWeight, newWeight);
            nextSum += sample.designWeight;
        }

        if (nextSum > 0.99 * previousSum) {
            break;
        }
        previousSum = nextSum;
    }

    density.valid = true;
    return density;
}

std::vector<double> CLOPModel::computeEstimatedOptimum(const std::vector<CLOPModelSample>& samples) const {
    if (samples.empty()) {
        std::vector<double> midpointValues;
        midpointValues.reserve(config_.parameters.size());
        for (const auto& parameter : config_.parameters) {
            midpointValues.push_back((parameter.minValue + parameter.maxValue) * 0.5);
        }
        return midpointValues;
    }

    std::vector<double> weightedSum(config_.parameters.size(), 0.0);
    double totalWeight = 0.0;
    for (const auto& sample : samples) {
        const double effectiveWeight = sample.designWeight;
        totalWeight += effectiveWeight;
        for (size_t parameterIndex = 0; parameterIndex < weightedSum.size(); ++parameterIndex) {
            weightedSum[parameterIndex] += effectiveWeight * sample.values[parameterIndex];
        }
    }

    if (totalWeight <= std::numeric_limits<double>::epsilon()) {
        std::vector<double> midpointValues;
        midpointValues.reserve(config_.parameters.size());
        for (const auto& parameter : config_.parameters) {
            midpointValues.push_back((parameter.minValue + parameter.maxValue) * 0.5);
        }
        return midpointValues;
    }

    std::vector<double> estimated(weightedSum.size(), 0.0);
    for (size_t parameterIndex = 0; parameterIndex < weightedSum.size(); ++parameterIndex) {
        estimated[parameterIndex] = weightedSum[parameterIndex] / totalWeight;
    }

    return estimated;
}

std::vector<CLOPRelevance> CLOPModel::computeRelevance(const std::vector<CLOPModelSample>& samples) const {
    constexpr size_t minSamples = 100;
    constexpr size_t minSamplesPerFeature = 10;
    constexpr double normalValueLikely = 1.645;   // one-sided 5 %
    constexpr double normalValueRelevant = 2.326; // one-sided 1 %

    const size_t dim = config_.parameters.size();
    const size_t numFeatures = featureCount();
    std::vector<CLOPRelevance> relevance(dim, CLOPRelevance::TooFewSamples);
    if (samples.size() < std::max(minSamples, minSamplesPerFeature * numFeatures)) {
        return relevance;
    }

    auto unweighted = samples;
    for (auto& sample : unweighted) {
        sample.designWeight = 1.0;
    }
    const auto model = fitQuadraticLogisticRegression(unweighted);

    // The covariance is taken from the scatter of the outcomes themselves ("sandwich"): draws make
    // them scatter less than the logistic model assumes.
    std::vector<double> hessian(numFeatures * numFeatures, 0.0);
    std::vector<std::vector<double>> influences;
    influences.reserve(unweighted.size());
    for (const auto& sample : unweighted) {
        auto features = buildFeatureVector(sample.normalizedValues);
        const double probability = sigmoid(evaluateQuadratic(model, sample.normalizedValues));
        const double hessianWeight = sample.observationWeight * probability * (1.0 - probability);
        for (size_t row = 0; row < numFeatures; ++row) {
            for (size_t col = 0; col <= row; ++col) {
                hessian[row * numFeatures + col] += hessianWeight * features[row] * features[col];
            }
        }
        const double residual = sample.observationWeight * (sample.outcome - probability);
        for (double& value : features) {
            value *= residual;
        }
        influences.push_back(std::move(features));
    }
    for (size_t row = 0; row < numFeatures; ++row) {
        hessian[row * numFeatures + row] += 1.0 / config_.priorVariance;
    }

    std::ranges::fill(relevance, CLOPRelevance::NotDetectable);
    const auto hessianFactor = choleskyFactor(hessian, numFeatures);
    if (hessianFactor.empty()) {
        return relevance;
    }
    std::vector<double> covariance(numFeatures * numFeatures, 0.0);
    for (auto& influence : influences) {
        solveLower(hessianFactor, influence);
        solveUpper(hessianFactor, influence);
        for (size_t row = 0; row < numFeatures; ++row) {
            for (size_t col = 0; col <= row; ++col) {
                covariance[row * numFeatures + col] += influence[row] * influence[col];
            }
        }
    }

    for (size_t parameterIndex = 0; parameterIndex < dim; ++parameterIndex) {
        std::vector<size_t> terms = { 1 + parameterIndex, 1 + dim + parameterIndex };
        size_t crossIndex = 1 + 2 * dim;
        for (size_t first = 0; first < dim; ++first) {
            for (size_t second = first + 1; second < dim; ++second, ++crossIndex) {
                if (first == parameterIndex || second == parameterIndex) {
                    terms.push_back(crossIndex);
                }
            }
        }

        // A parameter without a range (minimum equals maximum) has no terms of its own, and its
        // products must not keep the others from being tested.
        std::erase_if(terms, [&](size_t term) { return covariance[term * numFeatures + term] <= 0.0; });
        if (terms.empty()) {
            continue;
        }

        // terms is ascending, so only the filled lower triangle of the covariance is read.
        const size_t count = terms.size();
        std::vector<double> termCovariance(count * count, 0.0);
        std::vector<double> scaled(count, 0.0);
        for (size_t row = 0; row < count; ++row) {
            scaled[row] = model.coefficients[terms[row]];
            for (size_t col = 0; col <= row; ++col) {
                termCovariance[row * count + col] = covariance[terms[row] * numFeatures + terms[col]];
            }
        }
        const auto factor = choleskyFactor(termCovariance, count);
        if (factor.empty()) {
            continue;
        }
        solveLower(factor, scaled);
        const double chiSquare = std::inner_product(scaled.begin(), scaled.end(), scaled.begin(), 0.0);
        const double normalValue = chiSquareToNormal(chiSquare, count);
        if (normalValue > normalValueRelevant) {
            relevance[parameterIndex] = CLOPRelevance::Relevant;
        } else if (normalValue > normalValueLikely) {
            relevance[parameterIndex] = CLOPRelevance::Likely;
        }
    }

    return relevance;
}

double CLOPModel::computeDeltaLogLoss(
    const std::vector<CLOPModelSample>& samples,
    size_t offset,
    const std::vector<size_t>& foldIds,
    uint32_t folds,
    const std::vector<double>* overriddenOutcomes) const {

    const size_t recentCount = foldIds.size();
    double modelLogLoss = 0.0;
    double nullLogLoss = 0.0;

    for (size_t fold = 0; fold < static_cast<size_t>(folds); ++fold) {
        std::vector<CLOPModelSample> trainingSamples;
        trainingSamples.reserve(recentCount);

        double weightedOutcomeSum = 0.0;
        double weightedOutcomeWeight = 0.0;

        for (size_t localIndex = 0; localIndex < recentCount; ++localIndex) {
            if (foldIds[localIndex] == fold) {
                continue;
            }
            const size_t globalIndex = offset + localIndex;
            auto trainingSample = samples[globalIndex];
            if (overriddenOutcomes != nullptr) {
                trainingSample.outcome = (*overriddenOutcomes)[localIndex];
            }
            trainingSamples.push_back(std::move(trainingSample));

            const double effectiveWeight =
                trainingSamples.back().designWeight * trainingSamples.back().observationWeight;
            weightedOutcomeSum += effectiveWeight * trainingSamples.back().outcome;
            weightedOutcomeWeight += effectiveWeight;
        }

        if (trainingSamples.empty()) {
            continue;
        }

        const double nullProbability = clampProbability(
            weightedOutcomeWeight > 0.0 ? weightedOutcomeSum / weightedOutcomeWeight : 0.5);
        const auto model = fitQuadraticLogisticRegression(trainingSamples);

        for (size_t localIndex = 0; localIndex < recentCount; ++localIndex) {
            if (foldIds[localIndex] != fold) {
                continue;
            }

            const size_t globalIndex = offset + localIndex;
            const auto& validationSample = samples[globalIndex];
            const double outcome = overriddenOutcomes != nullptr
                ? (*overriddenOutcomes)[localIndex]
                : validationSample.outcome;
            const double weight = validationSample.designWeight * validationSample.observationWeight;

            const double predicted = clampProbability(sigmoid(
                evaluateQuadratic(model, validationSample.normalizedValues)));

            modelLogLoss -= weight * (outcome * std::log(predicted) + (1.0 - outcome) * std::log(1.0 - predicted));
            nullLogLoss -= weight * (outcome * std::log(nullProbability) + (1.0 - outcome) * std::log(1.0 - nullProbability));
        }
    }

    return nullLogLoss - modelLogLoss;
}

CLOPSignalEvidence CLOPModel::computeSignalEvidence(
    const std::vector<CLOPModelSample>& samples,
    const CLOPSignalTestConfig& testConfig,
    uint32_t seed) const {

    CLOPSignalEvidence evidence;
    if (samples.size() < 30 || testConfig.folds < 2 || testConfig.permutations == 0) {
        return evidence;
    }

    const size_t recentCount = std::min(samples.size(), static_cast<size_t>(std::max(testConfig.recentSamples, 30U)));
    const size_t offset = samples.size() - recentCount;

    std::mt19937 rng(seed == 0U ? 5489U : seed);
    const auto foldIds = buildFoldIds(recentCount, testConfig.folds, rng);
    const double observedDelta = computeDeltaLogLoss(samples, offset, foldIds, testConfig.folds, nullptr);
    auto permutedOutcomes = extractRecentOutcomes(samples, offset, recentCount);

    size_t noiseGreaterEqual = 0;
    double noiseSum = 0.0;
    double noiseSqSum = 0.0;
    for (uint32_t permutationIndex = 0; permutationIndex < testConfig.permutations; ++permutationIndex) {
        std::shuffle(permutedOutcomes.begin(), permutedOutcomes.end(), rng);
        const double noiseDelta = computeDeltaLogLoss(
            samples,
            offset,
            foldIds,
            testConfig.folds,
            &permutedOutcomes);
        if (noiseDelta >= observedDelta) {
            ++noiseGreaterEqual;
        }
        noiseSum += noiseDelta;
        noiseSqSum += noiseDelta * noiseDelta;
    }

    const double permutationCount = static_cast<double>(testConfig.permutations);
    const double noiseMean = noiseSum / permutationCount;
    const double noiseVar = std::max(noiseSqSum / permutationCount - noiseMean * noiseMean, 0.0);
    const double noiseStd = std::sqrt(noiseVar);

    evidence.available = true;
    evidence.deltaLogLoss = observedDelta;
    evidence.pNoise = static_cast<double>(noiseGreaterEqual) / permutationCount;
    evidence.zScore = noiseStd > 0.0 ? (observedDelta - noiseMean) / noiseStd : 0.0;
    return evidence;
}

CLOPModel::LogisticModel CLOPModel::fitQuadraticLogisticRegression(const std::vector<CLOPModelSample>& samples) const {
    LogisticModel model;
    const auto numFeatures = featureCount();
    model.coefficients.assign(numFeatures, 0.0);

    if (samples.empty()) {
        return model;
    }

    constexpr size_t maxIterations = 50;
    constexpr double convergenceThreshold = 1e-8;

    std::vector<double> gradient(numFeatures, 0.0);
    std::vector<double> hessian(numFeatures * numFeatures, 0.0);

    for (size_t iteration = 0; iteration < maxIterations; ++iteration) {
        std::ranges::fill(gradient, 0.0);
        std::ranges::fill(hessian, 0.0);

        for (const auto& sample : samples) {
            const auto features = buildFeatureVector(sample.normalizedValues);
            const double linearValue = std::inner_product(
                model.coefficients.begin(),
                model.coefficients.end(),
                features.begin(),
                0.0);
            const double probability = sigmoid(linearValue);
            const double effectiveWeight = sample.designWeight * sample.observationWeight;
            const double residual = effectiveWeight * (sample.outcome - probability);
            const double hessianWeight = effectiveWeight * probability * (1.0 - probability);

            for (size_t row = 0; row < numFeatures; ++row) {
                gradient[row] += residual * features[row];
                for (size_t col = row; col < numFeatures; ++col) {
                    hessian[row * numFeatures + col] += hessianWeight * features[row] * features[col];
                }
            }
        }

        double maxGrad = 0.0;
        for (size_t row = 0; row < numFeatures; ++row) {
            gradient[row] -= model.coefficients[row] / config_.priorVariance;
            hessian[row * numFeatures + row] += 1.0 / config_.priorVariance;
            maxGrad = std::max(maxGrad, std::abs(gradient[row]));
        }

        if (maxGrad < convergenceThreshold) {
            break;
        }

        for (size_t row = 0; row < numFeatures; ++row) {
            for (size_t col = row + 1; col < numFeatures; ++col) {
                hessian[col * numFeatures + row] = hessian[row * numFeatures + col];
            }
        }

        const auto step = solveByGaussElimination(hessian, gradient, numFeatures);
        for (size_t featureIndex = 0; featureIndex < numFeatures; ++featureIndex) {
            model.coefficients[featureIndex] += step[featureIndex];
        }
    }

    return model;
}

double CLOPModel::fitLogisticMean(const std::vector<CLOPModelSample>& samples) const {
    if (samples.empty()) {
        return 0.0;
    }

    double intercept = 0.0;
    constexpr size_t maxIterations = 50;
    constexpr double convergenceThreshold = 1e-8;

    for (size_t iteration = 0; iteration < maxIterations; ++iteration) {
        const double probability = sigmoid(intercept);
        double gradient = -intercept / config_.priorVariance;
        double hessian = 1.0 / config_.priorVariance;

        for (const auto& sample : samples) {
            const double effectiveWeight = sample.designWeight * sample.observationWeight;
            gradient += effectiveWeight * (sample.outcome - probability);
            hessian += effectiveWeight * probability * (1.0 - probability);
        }

        if (std::abs(gradient) < convergenceThreshold) {
            break;
        }

        intercept += gradient / hessian;
    }

    return intercept;
}

double CLOPModel::confidenceDeviation(double meanLogit, const std::vector<CLOPModelSample>& samples) const {
    const double probability = sigmoid(meanLogit);
    double precision = 1.0 / config_.priorVariance;

    for (const auto& sample : samples) {
        const double effectiveWeight = sample.designWeight * sample.observationWeight;
        precision += effectiveWeight * probability * (1.0 - probability);
    }

    return 1.0 / std::sqrt(std::max(precision, 1e-12));
}

size_t CLOPModel::featureCount() const {
    const size_t dimension = config_.parameters.size();
    const size_t linearTerms = dimension;
    const size_t diagonalTerms = dimension;
    const size_t crossTerms = dimension * (dimension - 1) / 2;
    return 1 + linearTerms + diagonalTerms + crossTerms;
}

std::vector<double> CLOPModel::buildFeatureVector(const std::vector<double>& normalizedValues) const {
    std::vector<double> featureVector;
    featureVector.reserve(featureCount());

    featureVector.push_back(1.0);
    featureVector.insert(featureVector.end(), normalizedValues.begin(), normalizedValues.end());

    for (const double value : normalizedValues) {
        featureVector.push_back(value * value);
    }

    for (size_t first = 0; first < normalizedValues.size(); ++first) {
        for (size_t second = first + 1; second < normalizedValues.size(); ++second) {
            featureVector.push_back(normalizedValues[first] * normalizedValues[second]);
        }
    }

    return featureVector;
}

double CLOPModel::evaluateQuadratic(
    const LogisticModel& model,
    const std::vector<double>& normalizedValues) const {

    const auto featureVector = buildFeatureVector(normalizedValues);
    return std::inner_product(
        model.coefficients.begin(),
        model.coefficients.end(),
        featureVector.begin(),
        0.0);
}

CLOPModel::ConditionalQuadratic CLOPModel::extractConditionalQuadratic(
    const CLOPWeightDensity& density,
    const std::vector<double>& point,
    size_t dimension) const {

    const size_t dim = config_.parameters.size();
    ConditionalQuadratic result;

    result.quadraticCoeff = density.coefficients[1 + dim + dimension];
    result.linearCoeff = density.coefficients[1 + dimension];

    size_t crossIndex = 2 * dim + 1;
    for (size_t first = 0; first < dim; ++first) {
        for (size_t second = first + 1; second < dim; ++second) {
            if (first == dimension) {
                result.linearCoeff += density.coefficients[crossIndex] * point[second];
            } else if (second == dimension) {
                result.linearCoeff += density.coefficients[crossIndex] * point[first];
            }
            ++crossIndex;
        }
    }

    return result;
}

std::vector<double> CLOPModel::sampleFromDensity(
    const CLOPWeightDensity& density,
    const std::vector<double>& startPoint,
    std::mt19937& rng) const {

    const size_t dim = config_.parameters.size();
    auto current = startPoint;
    constexpr uint32_t gibbsSweeps = 10;
    const double hSigma = config_.h * density.sigma;

    for (uint32_t sweep = 0; sweep < gibbsSweeps; ++sweep) {
        for (size_t paramIndex = 0; paramIndex < dim; ++paramIndex) {
            const auto [quadA, quadB] = extractConditionalQuadratic(density, current, paramIndex);

            const double scaledA = quadA / hSigma;
            const double scaledB = quadB / hSigma;

            if (scaledA < -1e-12) {
                const double variance = -1.0 / (2.0 * scaledA);
                const double mean = -scaledB / (2.0 * scaledA);
                const double stddev = std::sqrt(variance);
                std::normal_distribution<double> normalDist(mean, stddev);

                constexpr int32_t maxAttempts = 1000;
                bool accepted = false;
                for (int32_t attempt = 0; attempt < maxAttempts; ++attempt) {
                    const double candidate = normalDist(rng);
                    if (candidate >= -1.0 && candidate <= 1.0) {
                        current[paramIndex] = candidate;
                        accepted = true;
                        break;
                    }
                }
                if (!accepted) {
                    std::uniform_real_distribution<double> uniformDist(-1.0, 1.0);
                    current[paramIndex] = uniformDist(rng);
                }
            } else {
                std::uniform_real_distribution<double> uniformDist(-1.0, 1.0);
                current[paramIndex] = uniformDist(rng);
            }
        }
    }

    return current;
}

} // namespace QaplaTester
